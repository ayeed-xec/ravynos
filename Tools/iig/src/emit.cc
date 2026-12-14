// SPDX-License-Identifier: BSD-2-Clause
// Copyright (c) 2026 The ravynOS Authors

// The two emitters. Both are single passes over the model in input order: the
// same model always gives the same bytes (Docs/spec/iig.md, Determinism).

#include "emit.hh"

#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

namespace iig {
namespace {

std::string upper(const std::string &s) {
	std::string out = s;
	for (char &c : out) {
		if (c >= 'a' && c <= 'z') {
			c = static_cast<char>(c - 'a' + 'A');
		}
	}
	return out;
}

// The kernel's own headers and .cpp files spell these as trailing _Impl, and
// C_M_Args is the parameter list with names, exactly as the macro at
// IOUserServer.cpp:263 expands it.
std::string argsList(const Method &m) {
	std::string out;
	for (size_t i = 0; i < m.args.size(); i++) {
		if (i) {
			out += ", ";
		}
		out += m.args[i].type;
		if (!m.args[i].name.empty()) {
			out += " " + m.args[i].name;
		}
	}
	return out;
}

// An array parameter decays to a pointer, so its marshalled word is cast to
// the element type with a pointer qualifier rather than to an array.
std::string castTo(const Arg &a) {
	std::string type = a.type;
	if (!a.name.empty() && a.name.back() == ']' && !type.empty() && type.back() != '*') {
		type += " *";
	}
	return "(" + type + ")";
}

std::string guardFor(const Unit &unit) {
	return "_IIG_" + upper(unit.stem) + "_H";
}

bool hasOption(const Method &m, const char *name) {
	for (const std::string &o : m.opts) {
		if (o == name) {
			return true;
		}
	}
	return false;
}

// LOCALONLY: the kernel .cpp implements the method under its own name and no
// message ever carries it (IOUserServer.cpp:2422 IODispatchQueue::OnQueue,
// :2074 IOService::CreatePropertyMatchingDictionary), so it gets no _Impl, no
// _Invoke, no message ID and no Dispatch case. Overloads that differ only in
// argument types (IOService.iig:1087/:1121) stay distinct C++ overloads.
bool localOnly(const Method &m) {
	return hasOption(m, "localonly");
}

// A base class the unit does not declare itself lives in its own header
// (IODataQueueDispatchSource.iig:267 names IODispatchSource but never includes
// it); the kernel half needs it complete before the body.
std::vector<std::string> baseIncludes(const Unit &unit) {
	std::vector<std::string> out;
	for (const Class &c : unit.classes) {
		std::string base = c.base;
		size_t lt = base.find('<');
		if (lt != std::string::npos) {
			base = base.substr(0, lt);
		}
		if (base.empty() || base == c.name) {
			continue;
		}
		bool declaredHere = false;
		for (const Class &d : unit.classes) {
			if (d.name == base) {
				declaredHere = true;
			}
		}
		if (declaredHere) {
			continue;
		}
		std::string inc = "<" + unit.framework + "/" + base + ".h>";
		if (std::find(out.begin(), out.end(), inc) == out.end()) {
			out.push_back(inc);
		}
	}
	return out;
}

// The classes this unit declares, plus the ones its methods name: a forward
// declaration each, so the header compiles before its peers.
std::vector<std::string> forwardDecls(const Unit &unit) {
	std::vector<std::string> names;
	for (const Class &c : unit.classes) {
		names.push_back(c.name);
		std::string base = c.base;
		size_t lt = base.find('<');
		if (lt != std::string::npos) {
			base = base.substr(0, lt);
		}
		bool have = false;
		for (const std::string &n : names) {
			if (n == base) {
				have = true;
			}
		}
		if (!base.empty() && !have && base != c.name) {
			names.push_back(base);
		}
	}
	return names;
}

void emitIDs(std::string &out, const Unit &unit) {
	out += "// Message IDs are ours (ADR-61): 64-bit FNV-1a of the signature,\n";
	out += "// behind this one hook so a later stage can substitute Apple's table.\n";
	out += "#ifndef _IIG_MESSAGE_ID_H\n";
	out += "#define _IIG_MESSAGE_ID_H\n\n";
	out += "namespace iig {\n\n";
	out += "inline constexpr uint64_t message_id(const char * signature)\n";
	out += "{\n";
	out += "\tuint64_t hash = 0xcbf29ce484222325ULL;\n";
	out += "\tfor (; *signature; signature++) {\n";
	out += "\t\thash ^= (uint64_t)(unsigned char) *signature;\n";
	out += "\t\thash *= 0x100000001b3ULL;\n";
	out += "\t}\n";
	out += "\treturn hash;\n";
	out += "}\n\n";
	out += "}  // namespace iig\n\n";
	out += "#endif /* _IIG_MESSAGE_ID_H */\n\n";

	for (const Class &c : unit.classes) {
		for (const Method &m : c.methods) {
			if (localOnly(m)) {
				continue;
			}
			out += "inline constexpr uint64_t " + c.name + "_" + m.name +
			    "_ID = iig::message_id(\"" + c.name + "::" + m.name + "\");\n";
		}
		// No <C>_Instantiate_ID: IOKit/IOUserServer.h:56 already #defines
		// OSObject_Instantiate_ID, and a second definition cannot coexist.
	}
	out += "\n";
}

void emitArgsAndMessages(std::string &out, const Unit &unit) {
	std::vector<std::string> emitted;
	for (const Class &c : unit.classes) {
		for (const Method &m : c.methods) {
			if (localOnly(m)) {
				continue;
			}
			std::string macro = c.name + "_" + m.name + "_Args";
			// IOService.iig declares a method on both sides of `#if KERNEL`
			// (CreatePropertyMatchingDictionary, :1087/:1121); the second
			// identical macro would be a redefinition.
			if (std::find(emitted.begin(), emitted.end(), macro) != emitted.end()) {
				continue;
			}
			emitted.push_back(macro);
			out += "#define " + macro + " " + argsList(m) + "\n\n";

			// One 8-byte slot per argument, in declaration order
			// (Docs/spec/iig.md, Impl layout).
			size_t n = m.args.size();
			if (n) {
				out += "#pragma pack(4)\n";
				out += "struct " + c.name + "_" + m.name + "_Msg_Content {\n";
				out += "\tIORPCMessage __hdr;\n";
				out += "\tuint64_t __args[" + std::to_string(n) + "];\n";
				out += "};\n";
				out += "#pragma pack()\n";
				out += "struct " + c.name + "_" + m.name + "_Msg {\n";
				out += "\tIORPCMessageMach mach;\n";
				out += "\t" + c.name + "_" + m.name + "_Msg_Content content;\n";
				out += "};\n";
				out += "#pragma pack(4)\n";
				out += "struct " + c.name + "_" + m.name + "_Rpl_Content {\n";
				out += "\tIORPCMessage __hdr;\n";
				out += "\tkern_return_t __result;\n";
				out += "\tuint32_t __pad;\n";
				out += "\tuint64_t __args[" + std::to_string(n) + "];\n";
				out += "};\n";
				out += "#pragma pack()\n";
				out += "struct " + c.name + "_" + m.name + "_Rpl {\n";
				out += "\tIORPCMessageMach mach;\n";
				out += "\t" + c.name + "_" + m.name + "_Rpl_Content content;\n";
				out += "};\n\n";
			}
		}
	}
}

void emitMethodsMacro(std::string &out, const Class &c, const char *name, bool kernelHalf) {
	out += "#define " + c.name + "_" + name;
	if (!kernelHalf && c.owned) {
		// The kernel's own class declares these methods; pasting them again
		// would be a duplicate member (OSMetaClass.h:1832, _OS_ADD_METHODS).
		out += " \\\n\t\n\n";
		return;
	}
	bool any = false;
	for (const Method &m : c.methods) {
		if (kernelHalf) {
			if (localOnly(m)) {
				// Declared once: a class the kernel does not own pastes
				// C_Methods, which already names it, and a class the kernel
				// owns brings its own declaration for a virtual method it
				// overrides (libkern/c++/OSObject.h:261 `virtual bool init()`).
				// What is left is a static factory the kernel only implements
				// (IOUserServer.cpp:2074, IOService.iig:1087).
				if (!c.owned || m.isVirtual) {
					continue;
				}
				out += " \\\n\t" + std::string(m.isStatic ? "static " : "") + m.ret + " " +
				    m.name + "(" + argsList(m) + ");";
				any = true;
				continue;
			}
			// _Impl is what the kernel .cpp defines and Dispatch calls;
			// non-virtual on purpose: it is not a dext override point.
			out += " \\\n\t" + m.ret + " " + m.name + "_Impl(" + c.name + "_" + m.name + "_Args);";
			out += " \\\n\tkern_return_t " + m.name + "_Invoke(const IORPC rpc);";
		} else {
			if (m.isStatic) {
				out += " \\\n\tstatic " + m.ret + " " + m.name + "(" + argsList(m) + ");";
			} else {
				out += " \\\n\tvirtual " + m.ret + " " + m.name + "(" + argsList(m) + ");";
			}
		}
		any = true;
	}
	if (kernelHalf && c.owned) {
		// The kernel class is declared by its own header, which pastes this
		// macro into the class body; Dispatch is defined by the .iig.cpp.
		out += " \\\n\tvirtual kern_return_t Dispatch(const IORPC rpc);";
		any = true;
	}
	if (!any) {
		out += " \\\n\t";
	}
	out += "\n\n";
}

void emitKernelClassBody(std::string &out, const Class &c) {
	out += "class " + c.name +
	    (c.base.empty() ? std::string() : " : public " + c.base) + "\n";
	out += "{\n";
	out += "\tOSDeclareDefaultStructors(" + c.name + ");\n\n";
	out += "public:\n\n";
	out += c.name + "_Methods\n\n";
	out += c.name + "_KernelMethods\n\n";
	out += "\tvirtual kern_return_t Dispatch(const IORPC rpc) APPLE_KEXT_OVERRIDE;\n\n";
	// The kernel's .cpp owns the struct's layout (IOUserServer.cpp:195).
	out += "public:\n";
	out += "\t" + c.name + "_IVars * ivars;\n";
	out += "};\n\n";
}

void emitUserClassBody(std::string &out, const Class &c) {
	out += "class " + c.name +
	    (c.base.empty() ? std::string() : " : public " + c.base) + "\n";
	out += "{\n";
	out += "\tOSDeclareDefaultStructorsWithDispatch(" + c.name + ");\n\n";
	out += "public:\n\n";
	for (const Method &m : c.methods) {
		if (m.isStatic) {
			out += "\tstatic " + m.ret + " " + m.name + "(" + argsList(m) + ");\n\n";
		} else {
			out += "\tvirtual " + m.ret + " " + m.name + "(" + argsList(m) + ");\n\n";
		}
	}
	out += "};\n\n";
}

void emitClassDescription(std::string &out, const Class &c) {
	out += "#if !defined(KERNEL)\n";
	out += "struct OSClassDescription_" + c.name + "_t {\n";
	out += "\tOSClassDescription base;\n";
	out += "\tuint64_t methodOptions[" + std::to_string(c.methods.size()) + "];\n";
	out += "};\n";
	out += "inline OSClassDescription_" + c.name + "_t OSClassDescription_" + c.name + " = {\n";
	out += "\t{\n";
	out += "\t\t.descriptionSize = sizeof(OSClassDescription_" + c.name + "_t),\n";
	out += "\t\t.name = \"" + c.name + "\",\n";
	out += "\t\t.superName = \"" + c.base + "\",\n";
	out += "\t\t.methodOptionsSize = 2 * sizeof(uint64_t) * " + std::to_string(c.methods.size()) + ",\n";
	out += "\t},\n";
	for (const Method &m : c.methods) {
		uint64_t opts = 0;
		for (const std::string &o : m.opts) {
			if (o == "local") {
				opts |= 1ULL << 0;
			} else if (o == "localonly") {
				opts |= 1ULL << 1;
			} else if (o == "remote") {
				opts |= 1ULL << 2;
			} else if (o == "localhost") {
				opts |= 1ULL << 3;
			}
		}
		char buf[32];
		std::snprintf(buf, sizeof(buf), "0x%llxULL", (unsigned long long)opts);
		out += "\t" + std::string(buf) + ",  // " + m.name + "\n";
	}
	out += "};\n";
	out += "#endif /* !defined(KERNEL) */\n\n";
}

void emitOSActionSubclasses(std::string &out, const Unit &unit) {
	bool any = false;
	for (const Class &c : unit.classes) {
		for (const Method &m : c.methods) {
			if (m.typeTarget.empty() || m.typeTarget.compare(0, 9, "OSAction:") != 0) {
				continue;
			}
			if (!any) {
				out += "// One OSAction subclass per TYPE(OSAction::M): the dext-side\n";
				out += "// type the kernel matches with OSTypeID(OSAction).\n";
				any = true;
			}
			std::string sub = c.name + "_" + m.name;
			out += "class " + sub + " : public OSAction\n";
			out += "{\n";
			out += "\tOSDeclareDefaultStructorsWithDispatch(" + sub + ");\n";
			out += "};\n\n";
		}
	}
}

}  // namespace

std::string emitHeader(const Unit &unit) {
	std::string out;
	out += "/* Generated by Tools/iig from " + unit.source + ". Do not edit. */\n";
	out += "#ifndef " + guardFor(unit) + "\n";
	out += "#define " + guardFor(unit) + "\n\n";

	out += "#include <stdint.h>\n";
	out += "#include <stddef.h>\n";
	out += "#include <DriverKit/IOReturn.h>\n";
	out += "#include <DriverKit/IORPC.h>\n";
	for (const std::string &inc : unit.includes) {
		std::string name = inc;
		if (name.size() >= 4 && name.compare(name.size() - 4, 4, ".iig") == 0) {
			name = name.substr(0, name.size() - 4) + ".h";
		}
		out += "#include <" + name + ">\n";
	}
	for (const std::string &inc : baseIncludes(unit)) {
		out += "#include " + inc + "\n";
	}
	out += "\n";

	// Forward declarations come before the input's own decls: a typedef names a
	// class before the header defines it (OSObject.iig:50 `typedef OSObject *
	// OSObjectPtr`, OSObject.h:10).
	std::vector<std::string> fwd = forwardDecls(unit);
	for (const std::string &name : fwd) {
		out += "class " + name + ";\n";
	}
	if (!fwd.empty()) {
		out += "\n";
	}

	// The input's #defines first: an enum in the input may be spelled with one
	// (IOUserClient.iig:71 kIOUserClientMethodArgumentsCurrentVersion).
	for (const auto &d : unit.defines) {
		out += "#define " + d.first + " " + d.second + "\n";
	}
	if (!unit.defines.empty()) {
		out += "\n";
	}

	// The input's own typedefs, enums and constants, before anything uses them.
	for (const std::string &d : unit.decls) {
		out += d + "\n";
	}
	if (!unit.decls.empty()) {
		out += "\n";
	}

	emitIDs(out, unit);

	// Names the input only declares (`struct OSActionWaitToken;`,
	// OSAction.iig:36) keep their own spelling, and are skipped if a class
	// above already declared them.
	for (const std::string &d : unit.forwardTypes) {
		std::string bare = d.substr(d.find(' ') + 1);
		bool have = false;
		for (const std::string &n : fwd) {
			if (n == bare) {
				have = true;
			}
		}
		if (!have) {
			out += d + ";\n";
			fwd.push_back(bare);
		}
	}
	for (const std::string &n : forwardDecls(unit)) {
		out += "class " + n + ";\n";
	}
	if (!fwd.empty()) {
		out += "\n";
	}

	emitArgsAndMessages(out, unit);

	out += "#if KERNEL\n\n";
	for (const Class &c : unit.classes) {
		emitMethodsMacro(out, c, "Methods", false);
		emitMethodsMacro(out, c, "KernelMethods", true);
	}
	// The kernel's own class body pastes those macros, so it must be included
	// after them; the include is guarded, so the reverse order works too
	// (libkern/c++/OSObject.h:40 includes this file back).
	out += "#include <libkern/c++/OSObject.h>\n";
	for (const std::string &inc : unit.kernelIncludes) {
		if (inc == "<libkern/c++/OSObject.h>") {
			continue;
		}
		out += "#include " + inc + "\n";
	}
	out += "\n";
	bool haveIVars = false;
	for (const Class &c : unit.classes) {
		if (!c.owned) {
			out += "struct " + c.name + "_IVars;\n";
			haveIVars = true;
		}
	}
	if (haveIVars) {
		out += "\n";
	}
	for (const Class &c : unit.classes) {
		if (!c.owned) {
			emitKernelClassBody(out, c);
		}
	}
	out += "#else\n\n";
	for (const Class &c : unit.classes) {
		emitUserClassBody(out, c);
	}
	for (const Class &c : unit.classes) {
		emitClassDescription(out, c);
	}
	emitOSActionSubclasses(out, unit);
	out += "#endif /* KERNEL */\n\n";
	out += "#endif /* " + guardFor(unit) + " */\n";
	return out;
}

std::string emitImpl(const Unit &unit) {
	std::string out;
	out += "/* Generated by Tools/iig from " + unit.source + ". Do not edit. */\n\n";
	out += "#include <DriverKit/" + unit.stem + ".h>\n\n";
	out += "#if KERNEL\n\n";
	// IORPCMessageFromMach is kernel-side in IOKit/IORPC.h:201; DriverKit's
	// IORPC.h declares it only when !KERNEL (DriverKit/IORPC.h:196).
	out += "#include <IOKit/IORPC.h>\n\n";

	for (const std::string &block : unit.implBlocks) {
		out += block;
		if (block.back() != '\n') {
			out += "\n";
		}
	}
	if (!unit.implBlocks.empty()) {
		out += "\n";
	}

	for (const Class &c : unit.classes) {
		if (!c.owned) {
			out += "OSDefineMetaClassAndStructors(" + c.name + ", " + c.base + ")\n\n";
		}

		// Dispatch: match the exact ID, pass anything else up (IOUserServer.cpp:3159).
		out += "kern_return_t\n";
		out += c.name + "::Dispatch(\n";
		out += "\tconst IORPC rpc)\n";
		out += "{\n";
		if (c.methods.empty()) {
			out += "\treturn " + std::string(c.base.empty() ? "OSMetaClassBase" : c.base) +
				    "::Dispatch(rpc);\n";
		} else {
			size_t remote = 0;
			for (const Method &m : c.methods) {
				if (!localOnly(m)) {
					remote++;
				}
			}
			if (remote == 0) {
				out += "\treturn " + std::string(c.base.empty() ? "OSMetaClassBase" : c.base) +
				    "::Dispatch(rpc);\n";
			} else {
				// The kernel hands the request over already converted
				// (IOUserServer.cpp:3152-3157); IORPCMessageFromMach is the
				// !KERNEL spelling of the same step.
				out += "\tIORPCMessage * msg = rpc.kernelContent;\n";
				out += "\tif (!msg) {\n";
				out += "\t\treturn kIOReturnIPCError;\n";
				out += "\t}\n\n";
				out += "\tswitch (msg->msgid) {\n";
				for (const Method &m : c.methods) {
					if (localOnly(m)) {
						continue;
					}
					out += "\tcase " + c.name + "_" + m.name + "_ID:\n";
					out += "\t\treturn " + m.name + "_Invoke(rpc);\n";
				}
				out += "\t}\n\n";
				out += "\treturn " + std::string(c.base.empty() ? "OSMetaClassBase" : c.base) +
				    "::Dispatch(rpc);\n";
			}
		}
		out += "}\n\n";

		for (const Method &m : c.methods) {
			if (localOnly(m)) {
				continue;
			}
			out += "kern_return_t\n";
			out += c.name + "::" + m.name + "_Invoke(\n";
			out += "\tconst IORPC rpc)\n";
			out += "{\n";
			size_t n = m.args.size();
			if (n) {
				out += "\t" + c.name + "_" + m.name + "_Msg * request =\n";
				out += "\t    (typeof(request)) rpc.message;\n";
				out += "\t" + c.name + "_" + m.name + "_Rpl * reply =\n";
				out += "\t    (typeof(reply)) rpc.reply;\n\n";
				out += "\t";
				if (m.ret != "void") {
					out += m.ret + " result = ";
				}
				out += m.name + "_Impl(";
				for (size_t i = 0; i < n; i++) {
					if (i) {
						out += ", ";
					}
					out += castTo(m.args[i]) + " request->content.__args[" + std::to_string(i) + "]";
				}
				out += ");\n\n";
				if (m.ret != "void") {
					out += "\treply->content.__result = result;\n";
				}
			} else if (m.ret == "void") {
				out += "\t" + m.name + "_Impl();\n";
			} else {
				out += "\treturn " + m.name + "_Impl();\n";
			}
			out += "\treturn kIOReturnSuccess;\n";
			out += "}\n\n";
		}
	}

	out += "#endif /* KERNEL */\n";
	return out;
}

bool writeFile(const std::string &path, const std::string &text, std::string &error) {
	std::string tmp = path + ".iig-tmp";
	FILE *f = std::fopen(tmp.c_str(), "wb");
	if (!f) {
		error = "cannot write " + tmp;
		return false;
	}
	size_t written = std::fwrite(text.data(), 1, text.size(), f);
	std::fclose(f);
	if (written != text.size()) {
		error = "short write to " + tmp;
		std::remove(tmp.c_str());
		return false;
	}
	if (std::rename(tmp.c_str(), path.c_str()) != 0) {
		error = "cannot rename " + tmp + " to " + path;
		std::remove(tmp.c_str());
		return false;
	}
	return true;
}

}  // namespace iig

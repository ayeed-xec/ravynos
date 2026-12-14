// SPDX-License-Identifier: BSD-2-Clause
// Copyright (c) 2026 The ravynOS Authors

// The .iig dialect is ordinary C++ whose keywords are attributes: KERNEL,
// LOCAL, TYPE(C::M), QUEUENAME(x) (OSObject.iig:59-110). Clang expands the
// macros and evaluates the #if __IIG sections, so the parser reads the AST and
// never re-implements either. Everything the emitters know comes from here.

#include "parse.hh"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

#include "clang-c/Index.h"

namespace iig {
namespace {

std::string take(CXString s) {
	const char *c = clang_getCString(s);
	std::string out = c ? c : "";
	clang_disposeString(s);
	return out;
}

std::string lower(std::string s) {
	for (char &c : s) {
		if (c >= 'A' && c <= 'Z') {
			c = static_cast<char>(c - 'A' + 'a');
		}
	}
	return s;
}

bool isIigAttr(const std::string &a) {
	static const char *names[] = {
		"kernel", "native", "local", "localonly", "remote", "localhost",
		"invokereply", "reply", "portmakesend", "portcopysend", "target",
	};
	std::string head = lower(a.substr(0, a.find('(')));
	for (const char *n : names) {
		if (head == n) {
			return true;
		}
	}
	return head == "type" || head == "extends" || head == "queuename" || head == "name";
}

// The annotation string of an AnnotateAttr is its spelling. Its extent is not
// usable: an attribute that came from a macro expands to the rest of the file.
std::string annotation(CXCursor attr) {
	return lower(take(clang_getCursorSpelling(attr)));
}

std::vector<std::string> annotationsOf(CXCursor cursor, CXTranslationUnit tu) {
	std::vector<std::string> out;
	struct Collect {
		CXTranslationUnit tu;
		std::vector<std::string> *out;
	} state = { tu, &out };
	clang_visitChildren(
	    cursor,
	    [](CXCursor child, CXCursor, CXClientData data) {
		    auto *s = static_cast<Collect *>(data);
		    if (clang_getCursorKind(child) == CXCursor_AnnotateAttr) {
			    std::string a = annotation(child);
			    if (!a.empty()) {
				    s->out->push_back(a);
			    }
		    }
		    return CXChildVisit_Continue;
	    },
	    &state);
	return out;
}

// Every argument's own annotation, in declaration order.
std::vector<std::string> argAnnotations(CXCursor param, CXTranslationUnit tu) {
	std::vector<std::string> out;
	struct Collect {
		CXTranslationUnit tu;
		std::vector<std::string> *out;
	} state = { tu, &out };
	clang_visitChildren(
	    param,
	    [](CXCursor child, CXCursor, CXClientData data) {
		    auto *s = static_cast<Collect *>(data);
		    if (clang_getCursorKind(child) == CXCursor_AnnotateAttr) {
			    std::string a = annotation(child);
			    if (!a.empty()) {
				    s->out->push_back(a);
			    }
		    }
		    return CXChildVisit_Continue;
	    },
	    &state);
	return out;
}

std::string inner(const std::string &a) {
	size_t open = a.find('(');
	if (open == std::string::npos) {
		return "";
	}
	size_t close = a.rfind(')');
	if (close == std::string::npos || close <= open) {
		return "";
	}
	return a.substr(open + 1, close - open - 1);
}

std::string trim(const std::string &s) {
	size_t b = s.find_first_not_of(" \t\n");
	if (b == std::string::npos) {
		return "";
	}
	size_t e = s.find_last_not_of(" \t\n");
	return s.substr(b, e - b + 1);
}

std::string indentLines(const std::string &text, const std::string &pad) {
	std::string out;
	size_t start = 0;
	while (start <= text.size()) {
		size_t end = text.find('\n', start);
		if (end == std::string::npos) {
			end = text.size();
		}
		out += pad;
		out += text.substr(start, end - start);
		out += "\n";
		if (end == text.size()) {
			break;
		}
		start = end + 1;
	}
	return out;
}

struct Ctx {
	CXTranslationUnit tu;
	std::string path;
	Unit *unit;
	bool failed = false;
	std::string error;
};

bool fromMainFile(CXCursor cursor) {
	return clang_Location_isFromMainFile(clang_getCursorLocation(cursor)) != 0;
}

// A non-DriverKit header the input names while asking the kernel for it, in an
// #if KERNEL block or an @iig implementation body. That include is the input's
// way of saying the kernel already declares the class (OSObject.iig:31 names
// <libkern/c++/OSObject.h>; IOUserServer.iig's body names IOKit/IOUserServer.h),
// so only macros may be emitted for it. Scanned from the text: the compiler
// skips every such block with -D__IIG=1 and the AST never sees them.
void collectKernelIncludes(const std::string &text, bool kernelOnly,
    std::vector<std::string> &out) {
	std::vector<bool> outer;
	bool inKernel = !kernelOnly;
	std::string line;
	size_t start = 0;
	while (start <= text.size()) {
		size_t stop = text.find('\n', start);
		if (stop == std::string::npos) {
			stop = text.size();
		}
		std::string t = trim(text.substr(start, stop - start));
		start = stop + 1;
		if (!kernelOnly) {
			// An @iig implementation body is all kernel material.
		} else if (t.compare(0, 3, "#if") == 0) {
			outer.push_back(inKernel);
			inKernel = t.find("KERNEL") != std::string::npos &&
			    t.find('!') == std::string::npos;
			continue;
		} else if (t.compare(0, 4, "#els") == 0) {
			inKernel = !outer.empty() && !outer.back();
			continue;
		} else if (t.compare(0, 6, "#endif") == 0) {
			inKernel = !outer.empty() && outer.back();
			if (!outer.empty()) {
				outer.pop_back();
			}
			continue;
		}
		if (!inKernel || t.compare(0, 8, "#include") != 0) {
			continue;
		}
		size_t at = t.find_first_of("<\"");
		if (at == std::string::npos) {
			continue;
		}
		size_t end = t.find(t[at] == '<' ? '>' : '"', at + 1);
		if (end == std::string::npos) {
			continue;
		}
		std::string spelled = t.substr(at, end - at + 1);
		if (spelled.compare(1, 10, "DriverKit/") == 0) {
			continue;
		}
		if (std::find(out.begin(), out.end(), spelled) == out.end()) {
			out.push_back(spelled);
		}
	}
}

std::vector<std::string> kernelHeaderIncludes(const std::string &path) {
	std::vector<std::string> out;
	std::ifstream file(path);
	std::string text((std::istreambuf_iterator<char>(file)),
	    std::istreambuf_iterator<char>());
	collectKernelIncludes(text, true, out);
	return out;
}

// "a/b/DriverKit/OSObject.iig" -> "DriverKit/OSObject.iig": the last two
// components, so the header names its sibling include the way the input did.
std::string shortName(const std::string &path) {
	size_t last = path.find_last_of('/');
	std::string file = last == std::string::npos ? path : path.substr(last + 1);
	std::string dir = last == std::string::npos ? "" : path.substr(0, last);
	size_t prev = dir.find_last_of('/');
	std::string folder = prev == std::string::npos ? dir : dir.substr(prev + 1);
	if (folder.empty()) {
		return file;
	}
	return folder + "/" + file;
}

void addInclude(Ctx *ctx, const std::string &path) {
	if (path.size() < 4 || path.compare(path.size() - 4, 4, ".iig") != 0) {
		return;
	}
	std::string name = shortName(path);
	if (std::find(ctx->unit->includes.begin(), ctx->unit->includes.end(), name) !=
	    ctx->unit->includes.end()) {
		return;
	}
	ctx->unit->includes.push_back(name);
}

void addDefine(Ctx *ctx, CXCursor cursor) {
	// libclang's extent for a macro definition can cover just the name, so the
	// #define line is read from the source file the cursor points into.
	CXSourceLocation loc = clang_getCursorLocation(cursor);
	CXFile file = nullptr;
	unsigned line = 0;
	clang_getExpansionLocation(loc, &file, &line, nullptr, nullptr);
	if (!file || line == 0) {
		return;
	}
	std::ifstream in(take(clang_getFileName(file)));
	if (!in) {
		return;
	}
	std::string text;
	for (unsigned n = 1; n <= line && std::getline(in, text); n++) {
	}
	size_t hash = text.find('#');
	if (hash == std::string::npos) {
		return;
	}
	std::istringstream words(text.substr(hash + 1));
	std::string define;
	std::string name;
	words >> define >> name;
	if (define != "define" || name.empty()) {
		return;
	}
	std::string value;
	std::getline(words, value);
	size_t comment = value.find("//");
	if (comment != std::string::npos) {
		value = value.substr(0, comment);
	}
	value = trim(value);
	if (value.empty()) {
		return;  // a guard, not a setting
	}
	// The IIG_* attribute macros and the guard of the block that defines them
	// (OSObject.iig:35) are what the tool parses with; a generated header never
	// names them again. So are the names those macros are spelled through
	// (`LOCALONLY IIG_LOCALONLY`, `KERNEL IIG_KERNEL`), which would otherwise
	// redefine KERNEL inside a kernel header.
	static const char *const vocabulary[] = {
		"TYPE", "TARGET", "REPLY", "REMOTE", "LOCAL", "LOCALHOST", "LOCALONLY",
		"KERNEL", "NATIVE", "INVOKEREPLY", "PORTMAKESEND", "PORTCOPYSEND",
		"QUEUENAME", "IMPL", "SERIALIZABLE", "EXTENDS",
	};
	for (const char *word : vocabulary) {
		if (name == word || name.rfind(std::string(word) + "(", 0) == 0) {
			return;
		}
	}
	if (name.rfind("IIG_", 0) == 0 || name == "__IIG_ATTRIBUTES_DEFINED__") {
		return;
	}
	if (!value.empty() && value.back() == '\\') {
		return;  // a macro the next line continues
	}
	ctx->unit->defines.emplace_back(name, value);
}

// /*! ... @iig implementation ... @iig end ... */ belongs to the declaration
// below it; the body between the marks is copied into the .iig.cpp verbatim.
void addImplBlocks(Ctx *, CXCursor cursor, std::vector<std::pair<unsigned, std::string>> &blocks) {
	std::string text = take(clang_Cursor_getRawCommentText(cursor));
	size_t pos = 0;
	while ((pos = text.find("@iig implementation", pos)) != std::string::npos) {
		size_t start = text.find('\n', pos);
		if (start == std::string::npos) {
			break;
		}
		start++;
		size_t end = text.find("@iig end", start);
		if (end == std::string::npos) {
			break;
		}
		std::string body = text.substr(start, end - start);
		while (!body.empty() && (body.back() == '\n' || body.back() == ' ' || body.back() == '\t')) {
			body.pop_back();
		}
		CXSourceLocation loc = clang_getCursorLocation(cursor);
		unsigned offset = 0;
		clang_getExpansionLocation(loc, nullptr, nullptr, nullptr, &offset);
		std::string block = trim(body) + "\n";
		bool seen = false;
		for (const auto &b : blocks) {
			if (b.second == block) {
				seen = true;
			}
		}
		if (!seen) {
			blocks.emplace_back(offset, block);
		}
		pos = end + 8;
	}
}

void addMethod(Ctx *ctx, CXCursor cursor, std::vector<Method> &sink) {
	std::vector<std::string> annots = annotationsOf(cursor, ctx->tu);
	bool interesting = false;
	for (const std::string &a : annots) {
		if (isIigAttr(a)) {
			interesting = true;
		}
	}
	if (!interesting) {
		return;
	}

	Method m;
	m.name = take(clang_getCursorSpelling(cursor));
	CXType fn = clang_getCursorType(cursor);
	m.ret = take(clang_getTypeSpelling(clang_getResultType(fn)));
	m.isStatic = clang_CXXMethod_isStatic(cursor) != 0;
	m.isVirtual = clang_CXXMethod_isVirtual(cursor) != 0;
	m.deprecated = clang_getCursorAvailability(cursor) == CXAvailability_Deprecated;
	for (const std::string &a : annots) {
		m.opts.push_back(a);
		if (a.compare(0, 5, "type(") == 0) {
			m.typeTarget = inner(a);
		}
	}

	int argc = clang_Cursor_getNumArguments(cursor);
	for (int i = 0; i < argc; i++) {
		CXCursor p = clang_Cursor_getArgument(cursor, static_cast<unsigned>(i));
		Arg a;
		a.type = take(clang_getTypeSpelling(clang_getCursorType(p)));
		a.name = take(clang_getCursorSpelling(p));
		// libclang spells an array parameter with the dimension on the type
		// ("const char[1024]"). C++ wants it on the name, so move it there.
		if (!a.name.empty() && !a.type.empty() && a.type.back() == ']') {
			size_t open = a.type.rfind('[');
			if (open != std::string::npos) {
				a.name += a.type.substr(open);
				a.type.erase(open);
				while (!a.type.empty() && a.type.back() == ' ')
					a.type.pop_back();
			}
		}
		std::vector<std::string> pa = argAnnotations(p, ctx->tu);
		for (const std::string &s : pa) {
			if (isIigAttr(s)) {
				a.annot = s;
			}
		}
		m.args.push_back(a);
	}
	// IOService.iig declares a method on both sides of `#if KERNEL`
	// (CreatePropertyMatchingDictionary) and both reach the AST; one
	// declaration is enough for the macros and the .iig.cpp.
	for (const Method &have : sink) {
		if (have.name != m.name || have.args.size() != m.args.size()) {
			continue;
		}
		bool same = true;
		for (size_t i = 0; i < have.args.size(); i++) {
			if (have.args[i].type != m.args[i].type) {
				same = false;
			}
		}
		if (same) {
			return;
		}
	}
	sink.push_back(m);
}

// The direct base of a class, from the tokens between ':' and '{' of its own
// declaration: "public IOService", "public IORegistryEntry, public IOServicePM".
// Anything the dialect cannot express stops the run rather than being guessed.
std::string baseOf(CXCursor cursor, CXTranslationUnit tu) {
	CXSourceRange range = clang_getCursorExtent(cursor);
	CXToken *tokens = nullptr;
	unsigned count = 0;
	clang_tokenize(tu, range, &tokens, &count);
	std::string base;
	bool afterColon = false;
	int nested = 0;
	int bases = 0;
	for (unsigned i = 0; i < count; i++) {
		std::string tok = take(clang_getTokenSpelling(tu, tokens[i]));
		if (!afterColon) {
			if (tok == ":") {
				afterColon = true;
			}
			continue;
		}
		if (tok == "{" && nested == 0) {
			break;
		}
		if (tok == "<") {
			nested++;
		} else if (tok == ">") {
			nested--;
		} else if (tok == "," && nested == 0) {
			bases++;
			continue;
		}
		if (nested == 0 && (tok == "public" || tok == "private" || tok == "protected" ||
		    tok == "virtual")) {
			continue;
		}
		if (bases == 0) {
			base += (base.empty() ? "" : " ") + tok;
		}
	}
	clang_disposeTokens(tu, tokens, count);
	return base;
}

// The tokens of a declaration the input spells itself, comments dropped and a
// preprocessor directive inside the range skipped: a comment would comment out
// the rest of the line and the directive (IOUserClient.iig:405 puts
// IO_USER_CLIENT_METHOD_ARGUMENTS_CURRENT_VERSION inside an enum) is already
// carried by the unit's defines.
std::string declText(Ctx *ctx, CXCursor cursor) {
	CXSourceRange range = clang_getCursorExtent(cursor);
	CXToken *tokens = nullptr;
	unsigned count = 0;
	clang_tokenize(ctx->tu, range, &tokens, &count);
	std::string text;
	unsigned skipLine = 0;
	for (unsigned i = 0; i < count; i++) {
		CXSourceLocation loc = clang_getTokenLocation(ctx->tu, tokens[i]);
		CXFile file = nullptr;
		unsigned line = 0;
		unsigned column = 0;
		unsigned offset = 0;
		clang_getExpansionLocation(loc, &file, &line, &column, &offset);
		if (skipLine != 0 && line == skipLine) {
			continue;
		}
		skipLine = 0;
		if (clang_getTokenKind(tokens[i]) == CXToken_Comment) {
			continue;
		}
		std::string tok = take(clang_getTokenSpelling(ctx->tu, tokens[i]));
		if (tok == "#") {
			skipLine = line;
			continue;
		}
		text += (text.empty() ? "" : " ") + tok;
	}
	clang_disposeTokens(ctx->tu, tokens, count);
	return text;
}

void visitTopLevel(Ctx *ctx, CXCursor cursor, std::vector<std::pair<unsigned, std::string>> &blocks) {
	if (!fromMainFile(cursor)) {
		return;
	}
	CXCursorKind kind = clang_getCursorKind(cursor);
	if (kind == CXCursor_InclusionDirective) {
		CXFile file = clang_getIncludedFile(cursor);
		if (file) {
			addInclude(ctx, take(clang_getFileName(file)));
		}
		return;
	}
	if (kind == CXCursor_MacroDefinition) {
		addDefine(ctx, cursor);
		return;
	}
	if (kind == CXCursor_TypedefDecl || kind == CXCursor_EnumDecl ||
	    kind == CXCursor_VarDecl) {
		// The .iig's own typedefs, enums and constants: the generated header
		// must spell them again or method signatures do not resolve
		// (IODispatchQueue.iig:37-42, consumed at IODispatchQueue.h:501).
		std::string text = declText(ctx, cursor);
		if (!text.empty()) {
			ctx->unit->decls.push_back(text + ";");
		}
		return;
	}
	addImplBlocks(ctx, cursor, blocks);

	if (kind == CXCursor_ClassDecl || kind == CXCursor_StructDecl) {
		if (!clang_isCursorDefinition(cursor)) {
			// A name the input only mentions (OSContainer, OSData...):
			// declared, not defined here.
			std::string name = take(clang_getCursorSpelling(cursor));
			if (!name.empty()) {
				ctx->unit->forwardTypes.push_back(
				    std::string(kind == CXCursor_StructDecl ? "struct " : "class ") + name);
			}
			return;
		}
		std::vector<std::string> annots = annotationsOf(cursor, ctx->tu);
		Class c;
		c.name = take(clang_getCursorSpelling(cursor));
		c.base = baseOf(cursor, ctx->tu);
		bool iigClass = false;
		for (const std::string &a : annots) {
			if (a == "kernel") {
				c.kernel = true;
				iigClass = true;
			}
			if (a == "native") {
				c.native = true;
				iigClass = true;
			}
		}
		struct Collect {
			Ctx *ctx;
			Class *c;
		} state = { ctx, &c };
		clang_visitChildren(
		    cursor,
		    [](CXCursor child, CXCursor, CXClientData data) {
			    auto *s = static_cast<Collect *>(data);
			    CXCursorKind k = clang_getCursorKind(child);
			    if (k == CXCursor_CXXMethod || k == CXCursor_ConversionFunction) {
				    addMethod(s->ctx, child, s->c->methods);
			    }
			    return CXChildVisit_Continue;
		    },
		    &state);
		if (!iigClass && c.methods.empty()) {
			// A plain aggregate the input defines (IOMemoryDescriptor.iig:70
			// IOAddressSegment, IOUserClient.iig:104 IOUserClientMethodArguments):
			// its own method signatures and the kernel's headers use it, so the
			// header spells it again.
			if (kind == CXCursor_StructDecl || kind == CXCursor_UnionDecl) {
				std::string text = declText(ctx, cursor);
				if (!text.empty()) {
					ctx->unit->decls.push_back(text + ";");
				}
			}
			return;
		}
		ctx->unit->classes.push_back(c);
		return;
	}

	if (kind == CXCursor_FunctionDecl) {
		// Free functions are collected after the classes exist: their
		// EXTENDS(C) names the class they belong to.
		return;
	}
}

// Free functions carry one EXTENDS(C) annotation and belong to that class.
void collectFunctions(Ctx *ctx) {
	struct Collect {
		Ctx *ctx;
	} state = { ctx };
	clang_visitChildren(
	    clang_getTranslationUnitCursor(ctx->tu),
	    [](CXCursor child, CXCursor, CXClientData data) {
		    auto *s = static_cast<Collect *>(data);
		    if (!fromMainFile(child) || clang_getCursorKind(child) != CXCursor_FunctionDecl) {
			    return CXChildVisit_Continue;
		    }
		    std::vector<std::string> annots = annotationsOf(child, s->ctx->tu);
		    for (const std::string &a : annots) {
			    if (a.compare(0, 8, "extends(") != 0) {
				    continue;
			    }
			    std::string target = inner(a);
			    for (Class &c : s->ctx->unit->classes) {
				    if (c.name == target) {
					    addMethod(s->ctx, child, c.functions);
					    break;
				    }
			    }
		    }
		    return CXChildVisit_Continue;
	    },
	    &state);
}

}  // namespace

bool parse(const std::string &path, const std::string &framework,
    const std::vector<std::string> &clangArgs, Unit &unit, std::string &error) {
	unit = Unit();
	size_t slash = path.find_last_of('/');
	std::string file = slash == std::string::npos ? path : path.substr(slash + 1);
	std::string dir = slash == std::string::npos ? "." : path.substr(0, slash);
	unit.stem = file.substr(0, file.size() >= 4 ? file.size() - 4 : 0);
	unit.framework = framework;
	unit.source = framework + "/" + file;

	std::vector<std::string> args;
	bool haveIIG = false;
	bool haveLang = false;
	for (const std::string &a : clangArgs) {
		if (a.compare(0, 2, "-D") == 0 && a.find("__IIG") != std::string::npos) {
			haveIIG = true;
		}
		if (a.compare(0, 2, "-x") == 0 || a.compare(0, 5, "-std=") == 0) {
			haveLang = true;
		}
		args.push_back(a);
	}
	if (!haveIIG) {
		args.push_back("-D__IIG=1");
	}
	if (!haveLang) {
		args.emplace_back("-x");
		args.emplace_back("c++");
	}
	// The input is parsed from its own directory, so a peer .iig or a plain
	// header beside it resolves without the caller having to pass -I.
	args.push_back("-I" + dir);

	std::vector<const char *> argv;
	argv.reserve(args.size());
	for (const std::string &a : args) {
		argv.push_back(a.c_str());
	}

	CXIndex index = clang_createIndex(1 /* excludeDeclsFromPCH */, 0 /* diagnostics */);
	CXTranslationUnit tu = nullptr;
	CXErrorCode rc = clang_parseTranslationUnit2(index, path.c_str(), argv.data(),
	    static_cast<int>(argv.size()), nullptr, 0, CXTranslationUnit_DetailedPreprocessingRecord, &tu);
	if (rc != CXError_Success || !tu) {
		error = "cannot parse " + path + " (clang error " + std::to_string(static_cast<int>(rc)) + ")";
		clang_disposeIndex(index);
		return false;
	}

	unsigned ndiag = clang_getNumDiagnostics(tu);
	for (unsigned i = 0; i < ndiag; i++) {
		CXDiagnostic diag = clang_getDiagnostic(tu, i);
		if (clang_getDiagnosticSeverity(diag) >= CXDiagnostic_Error) {
			if (error.empty()) {
				error = "clang: " + take(clang_formatDiagnostic(diag,
				    clang_defaultDiagnosticDisplayOptions()));
			}
		}
		clang_disposeDiagnostic(diag);
	}
	if (!error.empty()) {
		clang_disposeTranslationUnit(tu);
		clang_disposeIndex(index);
		return false;
	}

	Ctx ctx;
	ctx.tu = tu;
	ctx.path = path;
	ctx.unit = &unit;

	std::vector<std::pair<unsigned, std::string>> blocks;
	struct TopLevel {
		Ctx *ctx;
		std::vector<std::pair<unsigned, std::string>> *blocks;
	} top = { &ctx, &blocks };
	clang_visitChildren(
	    clang_getTranslationUnitCursor(tu),
	    [](CXCursor child, CXCursor, CXClientData data) {
		    auto *pair = static_cast<TopLevel *>(data);
		    visitTopLevel(pair->ctx, child, *pair->blocks);
		    return CXChildVisit_Continue;
	    },
	    &top);

	if (ctx.failed) {
		error = ctx.error;
		clang_disposeTranslationUnit(tu);
		clang_disposeIndex(index);
		return false;
	}

	collectFunctions(&ctx);
	for (auto &block : blocks) {
		unit.implBlocks.push_back(block.second);
	}
	// The kernel already declares the class when the input includes its own
	// header (outside DriverKit/, inside #if KERNEL or an @iig implementation
	// body: OSObject.iig:31, IOUserServer.iig). Such a class gets macros only;
	// every other class needs the body emitted here, whatever its KERNEL
	// attribute says (IODispatchQueue is `class NATIVE KERNEL IODispatchQueue`
	// yet only IOKit/IOUserServer.h:112 forward-declares it).
	unit.kernelIncludes = kernelHeaderIncludes(path);
	for (const std::string &body : unit.implBlocks) {
		collectKernelIncludes(body, false, unit.kernelIncludes);
	}
	for (Class &c : unit.classes) {
		c.owned = !unit.kernelIncludes.empty();
	}

	clang_disposeTranslationUnit(tu);
	clang_disposeIndex(index);
	return true;
}

Class *Unit::find(const std::string &name) {
	for (Class &c : classes) {
		if (c.name == name) {
			return &c;
		}
	}
	return nullptr;
}

std::string dump(const Unit &unit) {
	std::string out;
	out += "unit " + unit.stem + "\n";
	out += "framework " + unit.framework + "\n";
	for (const std::string &i : unit.includes) {
		out += "include " + i + "\n";
	}
	for (const std::string &t : unit.forwardTypes) {
		out += "forward " + t + "\n";
	}
	for (const auto &d : unit.defines) {
		out += "define " + d.first + " " + d.second + "\n";
	}
	for (const std::string &b : unit.implBlocks) {
		out += "impl-block\n" + indentLines(b, "  ");
	}
	for (const Class &c : unit.classes) {
		out += "class " + c.name + " base=" + c.base + " kernel=" + (c.kernel ? "1" : "0") +
		    " native=" + (c.native ? "1" : "0") + " owned=" + (c.owned ? "1" : "0") + "\n";
		auto method = [&out](const Method &m, const char *kind) {
			out += "  " + std::string(kind) + " " + m.name + " ret=" + m.ret +
			    " static=" + (m.isStatic ? "1" : "0") + " virtual=" + (m.isVirtual ? "1" : "0") +
			    " args=" + std::to_string(m.args.size());
			for (const std::string &o : m.opts) {
				out += " " + o;
			}
			out += "\n";
			for (const Arg &a : m.args) {
				out += "    arg " + a.type + (a.name.empty() ? "" : " " + a.name) +
				    (a.annot.empty() ? "" : " " + a.annot) + "\n";
			}
		};
		for (const Method &m : c.methods) {
			method(m, "method");
		}
		for (const Method &m : c.functions) {
			method(m, "function");
		}
	}
	return out;
}

}  // namespace iig

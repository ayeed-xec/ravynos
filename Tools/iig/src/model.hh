// SPDX-License-Identifier: BSD-2-Clause
// Copyright (c) 2026 The ravynOS Authors

// The parsed model. One Unit per .iig input; the header and impl emitters and
// --dump-model all read only this, so the three cannot drift (Docs/spec/iig.md).

#pragma once

#include <string>
#include <utility>
#include <vector>

namespace iig {

struct Arg {
	std::string type;   // as written, typedefs preserved: "OSAction *"
	std::string name;
	std::string annot;  // "TYPE(OSAction::Cancel)" or "", one per argument
};

struct Method {
	std::string name;
	std::string ret;      // "kern_return_t"
	bool isStatic = false;
	bool isVirtual = false;
	bool deprecated = false;
	std::vector<Arg> args;
	std::vector<std::string> opts;  // KERNEL, LOCAL, TYPE, QUEUENAME, ...
	std::string typeTarget;         // TYPE(C::M), without the wrapper
};

struct Class {
	std::string name;
	std::string base;  // "OSObject"
	bool kernel = false;   // KERNEL on the class
	bool native = false;   // NATIVE on the class
	bool owned = false;    // the kernel declares this class itself
	std::vector<Method> methods;
	std::vector<Method> functions;  // free functions that EXTENDS this class
};

struct Unit {
	std::string stem;       // "OSObject"
	std::string source;     // "DriverKit/OSObject.iig", no absolute path
	std::string framework;  // "DriverKit"
	std::vector<std::string> includes;  // "DriverKit/OSObject.iig"
	std::vector<std::pair<std::string, std::string>> defines;  // name, value
	std::vector<std::string> implBlocks;  // @iig implementation bodies
	std::vector<std::string> kernelIncludes;  // headers the kernel already has
	std::vector<std::string> forwardTypes;  // declared-but-not-defined names
	std::vector<std::string> decls;  // typedefs/enums/consts, verbatim text
	std::vector<Class> classes;

	Class *find(const std::string &name);
};

// The model in stable text form, one line per fact, for the snapshots in
// Tests/iig/model/.
std::string dump(const Unit &unit);

}  // namespace iig

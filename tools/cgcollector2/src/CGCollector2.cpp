/**
 * File: CGCollector2.cpp
 * License: Part of the MetaCG project. Licensed under BSD 3 clause license. See LICENSE.txt file at
 * https://github.com/tudasc/metacg/LICENSE.txt
 */

#include "Completion.h"
#include "CompletionLLVM.h"
#include "cgcollector2/collector/CodeStatisticsCollector.h"
#include "cgcollector2/collector/DeclarationsCollector.h"
#include "cgcollector2/collector/FileInfoCollector.h"
#include "cgcollector2/collector/GlobalLoopDepthCollector.h"
#include "cgcollector2/collector/LinkageTypeCollector.h"
#include "cgcollector2/collector/LoopDepthCollector.h"
#include "cgcollector2/collector/MallocVariableCollector.h"
#include "cgcollector2/collector/NumConditionalBranchCollector.h"
#include "cgcollector2/collector/NumOperationsCollector.h"
#include "cgcollector2/collector/NumStatementsCollector.h"
#include "cgcollector2/collector/OverrideCollector.h"
#include "cgcollector2/collector/UniqueTypeCollector.h"

#include <clang/Basic/Version.h>
#include <clang/Tooling/ArgumentsAdjusters.h>
#include <clang/Tooling/CommonOptionsParser.h>
#include <clang/Tooling/Tooling.h>
#include <llvm/Support/Path.h>

#include "cgcollector2/CallGraphCollectionAction.h"

#include "cgcollector2/SharedDefs.h"
#include "cgcollector2/interface/CGC2Plugin.h"

#include "metacg/metadata/BuiltinMD.h"

#include "metacg/LoggerUtil.h"
#include <filesystem>

using namespace llvm::cl;

static OptionCategory cgc("CGCollector");

static opt<bool> captureCtorsDtors("capture-ctors-dtors",
                                   desc("Capture calls to Constructors and Destructors <default=false>"), init(false),
                                   cat(cgc));
static opt<bool> captureStackCtorsDtors(
    "capture-stack-ctors-dtors",
    desc("This is here for compatibility reasons and is ignored, it was originally used to:"
         "\nCapture calls to Constructors and Destructors of stack allocated variables."),
    init(false), Hidden, cat(cgc));

static opt<bool> captureNewDeleteCalls(
    "capture-new-delete-calls", desc("Capture calls to the new/new[] and delete/delete[] functions <default=false>"),
    init(false), cat(cgc));

static opt<bool> captureImplicits("capture-implicits",
                                  desc("Capture calls to functions that are only implicit like builtins and "
                                       "unspecified class-member-functions <default=false>"),
                                  init(false), cat(cgc));

static opt<bool> inferCtorsDtors("infer-ctors-dtors",
                                 desc("Infer calls to constructors and destructurs through inheritance chains and  "
                                      "infer calls to destructors based on scopes / lifetimes <default=false>"),
                                 init(false), cat(cgc));

static opt<std::string> cgout("cg-file", desc("Output file for the generated call graph"), cat(cgc));

enum class Collectors {
  CodeStatistics,
  Declarations,
  FileInfo,
  GlobalLoopDepth,
  LinkageType,
  LoopDepth,
  MallocVariable,
  NumConditionalBranches,
  NumStatements,
  NumOperations,
  OverrideMD,
  UniqueTypes,
  All,
  None
};

static list<Collectors> collectorList(
    desc("Builtin collections:"),
    values(clEnumValN(Collectors::None, "None", "don't use collectors"),
           clEnumValN(Collectors::CodeStatistics, "CodeStatistics", "number of declared variables"),
           clEnumValN(Collectors::Declarations, "Declarations", "file and line of every declaration of a function"),
           clEnumValN(Collectors::FileInfo, "FileInfo", "Filename and whether it is a system include"),
           clEnumValN(Collectors::GlobalLoopDepth, "GlobalLoopDepth", "global nesting level of loops "),
           clEnumValN(Collectors::LinkageType, "LinkageType", "whether a function is marked extern, static or inline"),
           clEnumValN(Collectors::LoopDepth, "LoopDepth", "nesting level of loops"),
           clEnumValN(Collectors::MallocVariable, "MallocVariable", "number of mallocs"),
           clEnumValN(Collectors::NumConditionalBranches, "NumConditionalBranches", "number of branches"),
           clEnumValN(Collectors::NumOperations, "NumOperations", "number of operations"),
           clEnumValN(Collectors::NumStatements, "NumStatements", "number of statements"),
           clEnumValN(Collectors::OverrideMD, "OverrideMD", "overriding and overridden functions"),
           clEnumValN(Collectors::UniqueTypes, "UniqueTypes", "number of unique types"),
           clEnumValN(Collectors::All, "All", "use all collectors")),
    cat(cgc));

static opt<int> metacgFormatVersion("metacg-format-version",
                                    desc("metacg file version to output, values={2,4}, default=2"), init(2), cat(cgc));

static opt<bool> outputDebugFormat(
    "output-debug-format", desc("write additional, redundant, information to improve file readability for humans"),
    init(false), cat(cgc));
/**
 * The classic CG construction and the AA one work a bit differently. The classic one inserts nodes for all function,
 * even if they are never called and do not call any functions themself, the AA one does only include functions that
 * either get called or are calling another function.
 */
static opt<bool> unused1("disable-classic-cgc", cat(cgc),
                         desc("This is only here to allow for direct substitution of the old cgcollector in scripts"),
                         Hidden);

static opt<std::string> outputAlias(
    "output", cat(cgc),
    desc("Alias for --cg-file, only here to allow for direct substitution of the old cgcollector in scripts"),
    callback([](const std::string& value) { cgout = value; }), Hidden);

static opt<AliasAnalysisLevel> aliasAssumption(
    "alias-model", desc("How to handle function pointers:"),
    values(clEnumVal(No, "Treat function pointers as own function, do not analyse"),
           clEnumVal(
               All,
               "Treat all available valid function signatures for a given function pointer as potential call target ")),
    cat(cgc), init(All));

static opt<bool> standalone("whole-program", desc("Treat all undefined functions as calls to shared libraries"),
                            cat(cgc), init(false));

static opt<bool> prune("prune", desc("Remove uncalled and undefined functions"), cat(cgc), init(false));

static list<std::string> pluginPaths("pluginPaths", desc("option list"), cat(cgc), CommaSeparated);
enum class LogLevel { Trace, Debug, Info, Warning, Error, /* Critical,*/ Off };
static opt<LogLevel> LoggingLevel("log-level", desc("Select log level"),
                                  values(clEnumValN(LogLevel::Trace, "trace", "Enable Trace and higher logs"),
                                         clEnumValN(LogLevel::Debug, "debug", "Enable Debug and higher logs"),
                                         clEnumValN(LogLevel::Info, "info", "Enable Info and higher logs"),
                                         clEnumValN(LogLevel::Warning, "warning", "Enable Warning and higher logs"),
                                         clEnumValN(LogLevel::Error, "error", "Enable only Error logs"),
                                         clEnumValN(LogLevel::Off, "off", "Disable all logging")),
                                  init(LogLevel::Info), cat(cgc));

static opt<std::string> toolchain(
    "toolchain",
    desc("Which clang based compiler toolchain to get compiler specific builtin headers from"),
    value_desc("clang based compiler to emulate"), init(""), cat(cgc));

/**
 * Asks the given compiler for its resource directory, which contains the compiler specific builtin headers
 * (stddef.h, stdarg.h, intrinsics, ...)
 * @param compiler the compiler to query, looked up via PATH if it is not a path
 * @return the resource directory, or an empty string if the compiler could not be queried
 */
std::string queryResourceDir(const std::string& compiler) {
  const std::string command = "'" + compiler + "' --print-resource-dir 2>/dev/null";
  FILE* pipe = popen(command.c_str(), "r");
  if (!pipe) {
    metacg::MCGLogger::logError("Could not run {}", command);
    return {};
  }
  std::string output;
  std::array<char, 128> buffer{};
  while (fgets(buffer.data(), buffer.size(), pipe) != nullptr) {
    output += buffer.data();
  }
  if (const int status = pclose(pipe); status != 0) {
    metacg::MCGLogger::logError("Querying the resource dir of {} failed (exit status {})", compiler,
                                WIFEXITED(status) ? WEXITSTATUS(status) : status);
    return {};
  }
  const llvm::StringRef resourceDir = llvm::StringRef(output).trim().rtrim('/');
  if (resourceDir.empty()) {
    metacg::MCGLogger::logError("{} did not print a resource dir", compiler);
    return {};
  }

  // The builtin headers in the resource dir need to fit the clang frontend cgcollector2 is linked against
  const llvm::StringRef toolchainMajor = llvm::sys::path::filename(resourceDir).split('.').first;
  if (toolchainMajor != std::to_string(CLANG_VERSION_MAJOR)) {
    metacg::MCGLogger::logWarn(
        "The toolchain's resource dir {} seems to belong to clang {}, but cgcollector2 uses clang {}",
        resourceDir.str(), toolchainMajor.str(), CLANG_VERSION_MAJOR);
  }
  return resourceDir.str();
}

/**
 * Creates an adjuster that makes the clang frontend use the given resource dir.
 * The argument is inserted directly after the compiler, so a -resource-dir given in the compile command takes
 * precedence. ClangTool only injects its own resource dir if none is present, so this replaces it.
 */
clang::tooling::ArgumentsAdjuster getResourceDirAdjuster(const std::string& resourceDir) {
  return [resourceDir](const clang::tooling::CommandLineArguments& args, llvm::StringRef) {
    clang::tooling::CommandLineArguments adjusted(args);
    adjusted.insert(adjusted.empty() ? adjusted.end() : adjusted.begin() + 1, "-resource-dir=" + resourceDir);
    return adjusted;
  };
}

cgcollector2::Plugin* loadPlugin(const std::string& pluginPath) {
  metacg::MCGLogger::logDebug("Loading plugin");
  std::string err;
  auto lib = llvm::sys::DynamicLibrary::getPermanentLibrary(pluginPath.c_str(), &err);
  if (!lib.isValid()) {
    metacg::MCGLogger::logError("Cannot locate the library at {}!\n Reason: {}", pluginPath, err);
    return nullptr;
  }
  metacg::MCGLogger::logTrace("Getting collection object from plugin {}", pluginPath);
  void* sym = lib.getAddressOfSymbol("getPlugin");
  if (!sym) {
    metacg::MCGLogger::logError("Could not load collectors from plugin, no Function \"getPlugin()\"!");
    return nullptr;
  }
  auto getPlugin = reinterpret_cast<cgcollector2::Plugin* (*)()>(sym);
  cgcollector2::Plugin* loadedPlugin = getPlugin();
  metacg::MCGLogger::logInfo("Successfully loaded Plugin: {}", loadedPlugin->getPluginName());
  return loadedPlugin;
}

int main(int argc, const char** argv) {
#if (LLVM_VERSION_MAJOR >= 10) && (LLVM_VERSION_MAJOR <= 12)
  clang::tooling::CommonOptionsParser OP(argc, argv, cgc);
#else
  auto ParseResult = clang::tooling::CommonOptionsParser::create(argc, argv, cgc);
  if (auto result = metacg::completion::handleCompletion(
          argc, argv, [](std::string_view partial) { metacg::completion::completeLLVMOptions(partial, cgc); })) {
    return *result;
  }
  if (!ParseResult) {
    llvm::errs() << toString(ParseResult.takeError()) << "\n";
    return -1;
  }
  clang::tooling::CommonOptionsParser& OP = ParseResult.get();
#endif

  spdlog::level::level_enum logLevel;
  switch (LoggingLevel) {
    case LogLevel::Trace:
      logLevel = spdlog::level::trace;
      break;
    case LogLevel::Debug:
      logLevel = spdlog::level::debug;
      break;
    case LogLevel::Info:
      logLevel = spdlog::level::info;
      break;
    case LogLevel::Warning:
      logLevel = spdlog::level::warn;
      break;
    case LogLevel::Error:
      logLevel = spdlog::level::err;
      break;
    case LogLevel::Off:
      logLevel = spdlog::level::off;
      break;
    default:
      __builtin_unreachable();
  }
  metacg::MCGLogger::instance().getConsole()->set_level(logLevel);
  metacg::MCGLogger::instance().getErrConsole()->set_level(logLevel);

  clang::tooling::ClangTool CT(OP.getCompilations(), OP.getSourcePathList());
  if (!toolchain.empty()) {
    const std::string resourceDir = queryResourceDir(toolchain);
    if (resourceDir.empty()) {
      return -1;
    }
    metacg::MCGLogger::logDebug("Using resource dir of {} at {}", toolchain.getValue(), resourceDir);
    CT.appendArgumentsAdjuster(getResourceDirAdjuster(resourceDir));
  }

  std::vector<cgcollector2::Plugin*> mcs = {};
  constexpr int numberOfBuiltinCollectors = static_cast<std::underlying_type_t<Collectors>>(Collectors::All);
  mcs.reserve(numberOfBuiltinCollectors + pluginPaths.size());

  if (collectorList.empty() || llvm::is_contained(collectorList, Collectors::None)) {
    metacg::MCGLogger::logInfo("No collector-suite specified, disabling all collectors");
  } else {
    if (llvm::is_contained(collectorList, Collectors::All)) {
      metacg::MCGLogger::logInfo("Enabling all built in collectors");
    }
    // Builtin Metadata Collection
    if (llvm::is_contained(collectorList, Collectors::CodeStatistics) ||
        llvm::is_contained(collectorList, Collectors::All)) {
      mcs.push_back(new CodeStatisticsCollector());
    }

    if (llvm::is_contained(collectorList, Collectors::Declarations) ||
        llvm::is_contained(collectorList, Collectors::All)) {
      mcs.push_back(new DeclarationsCollector());
    }

    if (llvm::is_contained(collectorList, Collectors::FileInfo) || llvm::is_contained(collectorList, Collectors::All)) {
      mcs.push_back(new FileInfoCollector());
    }

    if (llvm::is_contained(collectorList, Collectors::GlobalLoopDepth) ||
        llvm::is_contained(collectorList, Collectors::All)) {
      mcs.push_back(new GlobalLoopDepthCollector());
    }

    if (llvm::is_contained(collectorList, Collectors::LinkageType) ||
        llvm::is_contained(collectorList, Collectors::All)) {
      mcs.push_back(new LinkageTypeCollector());
    }

    if (llvm::is_contained(collectorList, Collectors::LoopDepth) ||
        llvm::is_contained(collectorList, Collectors::All)) {
      mcs.push_back(new LoopDepthCollector());
    }

    if (llvm::is_contained(collectorList, Collectors::MallocVariable) ||
        llvm::is_contained(collectorList, Collectors::All)) {
      mcs.push_back(new MallocVariableCollector());
    }

    if (llvm::is_contained(collectorList, Collectors::NumConditionalBranches) ||
        llvm::is_contained(collectorList, Collectors::All)) {
      mcs.push_back(new NumConditionalBranchCollector());
    }

    if (llvm::is_contained(collectorList, Collectors::NumOperations) ||
        llvm::is_contained(collectorList, Collectors::All)) {
      mcs.push_back(new NumOperationsCollector());
    }

    if (llvm::is_contained(collectorList, Collectors::NumStatements) ||
        llvm::is_contained(collectorList, Collectors::All)) {
      mcs.push_back(new NumberOfStatementsCollector());
    }

    if (llvm::is_contained(collectorList, Collectors::OverrideMD) ||
        llvm::is_contained(collectorList, Collectors::All)) {
      mcs.push_back(new OverrideCollector());
    }

    if (llvm::is_contained(collectorList, Collectors::UniqueTypes) ||
        llvm::is_contained(collectorList, Collectors::All)) {
      mcs.push_back(new UniqueTypeCollector());
    }
  }

  // Plugin Metadata Collection
  for (const auto& pluginPath : pluginPaths) {
    metacg::MCGLogger::logInfo("Loading external collector from: {}", pluginPath);
    if (cgcollector2::Plugin* p = loadPlugin(pluginPath); p) {
      mcs.push_back(p);
    }
  }
  std::filesystem::path cgoutPath;

  if (!cgout.getValue().empty()) {
    cgoutPath = std::filesystem::absolute(std::filesystem::path(cgout.getValue()));
  }

  std::unique_ptr<CallGraphCollectorAction> const cgca2 = std::make_unique<CallGraphCollectorAction>(
      mcs, metacgFormatVersion, outputDebugFormat, captureCtorsDtors, captureNewDeleteCalls, captureImplicits,
      inferCtorsDtors, prune, standalone, aliasAssumption, cgoutPath);

  CT.run(clang::tooling::newFrontendActionFactory<CallGraphCollectorAction>(cgca2.get()).get());

  for (auto& entry : mcs) {
    delete entry;
  }

  return 0;
}

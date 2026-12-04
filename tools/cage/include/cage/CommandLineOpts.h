//
// Created by tim on 30.11.26.
//

#ifndef METACG_COMMANDLINEOPTS_H
#define METACG_COMMANDLINEOPTS_H

using namespace llvm::cl;

static OptionCategory cageOpts("CaGe");

static opt<bool> cageVerbose("cage-verbose", desc("Print debugging output"), cat(cageOpts), init(false));

static opt<cage::PTAType> pta(
    "pta", desc("Points-to analysis of indirect calls:"),
    values(clEnumValN(cage::PTAType::No, "no", "Ignore indirect calls"),
           clEnumValN(
               cage::PTAType::BySignature, "signature",
               "Treat all available valid function signatures for a given function pointer as potential call target ")),
    cat(cageOpts), init(cage::PTAType::No));

enum class OutputTypes { File, Embed };

static list<OutputTypes> outputTypeBits(desc("Where to output the graph"),
                                        values(clEnumValN(OutputTypes::File, "file", " Output into separate file"),
                                               clEnumValN(OutputTypes::Embed, "embed",
                                                          "Embed the graph into the metacg section of the binary")),
                                        cat(cageOpts));

static opt<std::string> cgout("cg-file", desc("Output file for the generated call graph"), cat(cageOpts), init(""));

static list<std::string> pluginPaths("plugin-paths", desc("option list"), cat(cageOpts), CommaSeparated);

#if LLVM_VERSION_MAJOR >= 24
static llvm::Error parseArguments(llvm::ArrayRef<const char*> Args) {
  llvm::SmallVector<const char*, 0> Argv = {"CaGe"};
  append_range(Argv, Args);
  std::string Msg;
  llvm::raw_string_ostream OS(Msg);
  if (!ParseCommandLineOptions(Argv.size(), Argv.data(), "", &OS))
    return llvm::createStringError(llvm::StringRef(Msg).trim());
  return llvm::Error::success();
}
#endif

#endif  // METACG_COMMANDLINEOPTS_H

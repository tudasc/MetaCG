/**
 * File: Plugin.cpp
 * License: Part of the MetaCG project. Licensed under BSD 3 clause license. See LICENSE.txt file at
 * https://github.com/tudasc/metacg/LICENSE.txt
 */
#include "cage/CaGe.h"
#include "cage/interface/CaGePlugin.h"

#include "cage/generator/CallGraphEmbedder.h"
#include "cage/generator/CallgraphGenerator.h"
#include "cage/generator/FileExporter.h"

#include "cage/CommandLineOpts.h"

using namespace llvm;



namespace cage {

Plugin* loadPlugin(const std::string& pluginPath) {
  metacg::MCGLogger::logDebug("Loading plugin");
  std::string err;
  auto lib = llvm::sys::DynamicLibrary::getPermanentLibrary(pluginPath.c_str(), &err);
  if (!lib.isValid()) {
    metacg::MCGLogger::logError("cannot locate the library at {}!", pluginPath);
    metacg::MCGLogger::logError("Reason: {}", err);
    return nullptr;
  }
  metacg::MCGLogger::logTrace("Getting collection object from plugin {}", pluginPath);
  void* sym = lib.getAddressOfSymbol("getPlugin");
  if (!sym) {
    metacg::MCGLogger::logError("Could not load collectors from plugin, no Function \"getPlugin()\"!");
    return nullptr;
  }
  auto getPlugin = reinterpret_cast<Plugin* (*)()>(sym);
  Plugin* loadedPlugin = getPlugin();
  metacg::MCGLogger::logInfo("Successfully loaded Plugin: {}", loadedPlugin->getPluginName());
  return loadedPlugin;
}

PreservedAnalyses CaGe::run(Module& M, ModuleAnalysisManager& MA) {
  if (cageVerbose) {
    outs() << "Running CaGe in verbose mode\n";
  }

  // Write to file if:
  // (1) Output file name is explicitly given
  // (2) Option for file output is set, or
  // (3) No alternative output option is specified.


  bool writeToFile = !cgout.empty() || is_contained(outputTypeBits,OutputTypes::File) || outputTypeBits.empty();

  // To determine output file, first check explicit option
  std::string outfile = cgout.getValue();
  if (writeToFile && outfile.empty()) {
    // If empty, check environment variable
    if (const auto* cgNameEnv = std::getenv("CAGE_CG")) {
      outfile = cgNameEnv;
    } else {
      // Default output file
      outfile = "cage_callgraph.mcg";
    }
  }

  Generator gen(pta);
  if (writeToFile) {
    gen.addPlugin(std::make_unique<FileExporter>(outfile));
  }
  if (is_contained(outputTypeBits, OutputTypes::Embed)) {
    gen.addPlugin(std::make_unique<GraphEmbedder>(M));
  }

  // Load external plugins
  for (const auto& pluginPath : pluginPaths) {
    metacg::MCGLogger::logInfo("Loading external plugin from: {}", pluginPath);
    if (auto p = std::unique_ptr<Plugin>(loadPlugin(pluginPath))) {
      gen.addPlugin(std::move(p));
    }
  }

  if (!gen.run(M, &MA))
    return PreservedAnalyses::all();

  return PreservedAnalyses::none();
}
}  // namespace cage

auto passBuilderCallbacks = [](PassBuilder& PB) {
  // allow registration via optlevel (non-lto)
#if LLVM_VERSION_MAJOR >= 20
  PB.registerOptimizerLastEPCallback([PB](ModulePassManager& PM, OptimizationLevel, ThinOrFullLTOPhase) {
#else
  PB.registerOptimizerLastEPCallback([](ModulePassManager& PM, OptimizationLevel) {
#endif
    outs() << "Registering CaGe to run during opt\n";
    PM.addPass(cage::CaGe());
  });

  // registering via optlevel during lto appears to still be broken
  PB.registerFullLinkTimeOptimizationLastEPCallback([](ModulePassManager& PM, OptimizationLevel o) {
    outs() << "Registering CaGe to run during full LTO\n";
    PM.addPass(cage::CaGe());
  });

  // allow registration via pipeline parser
  PB.registerPipelineParsingCallback(
      [](StringRef Name, ModulePassManager& MPM, ArrayRef<llvm::PassBuilder::PipelineElement>) {
        if (Name == "CaGe") {
          outs() << "Registering CaGe to run as pipeline described\n";
          MPM.addPass(cage::CaGe());

          return true;
        } else {
          outs() << "Did not register CaGe\n";
        }
        return false;
      });
};


llvm::PassPluginLibraryInfo getPluginInfo() {

#if LLVM_VERSION_MAJOR >= 24
  return {
    LLVM_PLUGIN_API_VERSION, "CaGe", "0.2", passBuilderCallbacks,nullptr,parseArguments
  };
#else
  return {
    LLVM_PLUGIN_API_VERSION, "CaGe", "0.2", passBuilderCallbacks,nullptr
  };
#endif

}

extern "C" LLVM_ATTRIBUTE_WEAK ::llvm::PassPluginLibraryInfo llvmGetPassPluginInfo() { return getPluginInfo(); }


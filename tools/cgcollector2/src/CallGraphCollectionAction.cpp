/**
 * File: CallGraphCollectionAction.cpp
 * License: Part of the MetaCG project. Licensed under BSD 3 clause license. See LICENSE.txt file at
 * https://github.com/tudasc/metacg/LICENSE.txt
 */

#include "cgcollector2/CallGraphCollectionAction.h"
#include "cgcollector2/CallGraphNodeGenerator.h"
#include "cgcollector2/FunctionSignatureUtil.h"
#include "cgcollector2/interface/CGC2Plugin.h"
#include "cgcollector2/metadata/exported/AllAliasMetadata.h"
#include "cgcollector2/metadata/exported/FunctionSignatureMetadata.h"
#include "cgcollector2/metadata/internal/ASTNodeMetadata.h"
#include "metacg/LoggerUtil.h"

#include "metacg/MCGManager.h"
#include "metacg/io/MCGWriter.h"
#include "metacg/io/VersionFourMCGWriter.h"
#include "metacg/io/VersionTwoMCGWriter.h"
#include "metacg/metadata/CallTypeMD.h"

#include "clang/AST/ASTDumper.h"

#include <fstream>

void CallGraphCollectorConsumer::HandleTranslationUnit(clang::ASTContext& Context) {
  std::string dumpString;
  llvm::raw_string_ostream llvmStringOstream(dumpString);
  Context.getTranslationUnitDecl()->dump(llvmStringOstream);
  metacg::MCGLogger::logTrace("\n{}\n", dumpString);

  auto& mcgm = metacg::graph::MCGManager::get();
  mcgm.resetManager();
  mcgm.addToManagedGraphs("newGraph", std::make_unique<metacg::Callgraph>());
  auto callgraph = mcgm.getCallgraph();
  CallGraphNodeGenerator graphGenerator(callgraph, captureCtorsDtors, captureNewDeleteCalls, captureImplicits,
                                        inferCtorsDtors, standalone, level, sema);

  graphGenerator.TraverseDecl(Context.getTranslationUnitDecl());

  // Augment the graph with alias information if this the only TU we will get
  // if other TUs are present, overestimation needs to be done during merge
  if (level == AliasAnalysisLevel::All) {
    addOverestimationEdges(callgraph);
  }

  metacg::MCGLogger::logInfo("Successfully Created Callgraph");
  metacg::MCGLogger::logInfo("Running Metadata Collectors");
  for (auto& c : mcs) {
    metacg::MCGLogger::logDebug("Running: {}", c->getPluginName());
    for (const auto& node : callgraph->getNodes()) {
      if (!node->has<ASTNodeMetadata>()) {
        // This is because we currently do not attach ast node metadata to function pointers
        continue;
      }
      auto nodeDecl = node->get<ASTNodeMetadata>()->getFunctionDecl();
      auto md = c->computeForDecl(nodeDecl);
      if (md) {
        node->addMetaData(std::move(md));
      }
    }
    c->computeForGraph(callgraph);
  }

  if (prune) {
    metacg::MCGLogger::logInfo("Pruning callgraph");
    for (const auto& node : callgraph->getNodes()) {
      //Nodes without a body can have callers, so check for all three
      if (!node->getHasBody() && callgraph->getCallees(node->getId()).empty() && callgraph->getCallers(node->getId()).empty()) {
        callgraph->erase(node->getId());
      }
    }
  }

  std::unique_ptr<metacg::io::MCGWriter> mcgWriter = metacg::io::createWriter(mcgVersion, metacg::getMetaCGGeneratorInfo("CGCollector2"));
  if (mcgVersion == 4) {
    static_cast<metacg::io::VersionFourMCGWriter*>(mcgWriter.get())->setUseNamesAsIds(outputDebugFormat);
    static_cast<metacg::io::VersionFourMCGWriter*>(mcgWriter.get())->setExportSorted(outputDebugFormat);
  } else if (mcgVersion == 2) {
    static_cast<metacg::io::VersionTwoMCGWriter*>(mcgWriter.get())->setExportSorted(outputDebugFormat);
  }
  metacg::io::JsonSink js;
  mcgWriter->write(callgraph, js);
  std::string filename;

  if (cgout.empty()) {
    auto& sm = Context.getSourceManager();
    filename = sm.getFileEntryRefForID(sm.getMainFileID())->getName().str();
    filename = filename.substr(0, filename.find_last_of('.')) + ".mcg";
  } else {
    filename = cgout;
  }
  std::ofstream file(filename);
  metacg::MCGLogger::logInfo("Writing to file: {}", filename);
  file << js.getJson() << std::endl;
}

void CallGraphCollectorConsumer::addOverestimationEdges(metacg::Callgraph* callgraph) {
  metacg::MCGLogger::logTrace("Available nodes:");
  // Build datastructure mapping a signature to all node id's with the same signature
  std::unordered_map<FunctionSignature, std::vector<size_t>> signatureToNodeIdMap;
  for (auto& node : callgraph->getNodes()) {
    if (node->has<FunctionSignatureMetadata>()) {
      std::ostringstream stream;
      stream << node->get<FunctionSignatureMetadata>()->ownSignature;
      metacg::MCGLogger::logTrace("{}'s signature is: {} ", node->getFunctionName(), stream.str());
      signatureToNodeIdMap[node->get<FunctionSignatureMetadata>()->ownSignature].push_back(node->getId());
    } else {
      metacg::MCGLogger::logError("{} has no signature attached", node->getFunctionName());
    }
  }

  // This makes it so a potential function: foo(int (*funcptr)());
  // will potentially call all functions with the signature int (void)
  // This is behavior that was implemented in the classic cgcollector
  metacg::MCGLogger::logInfo("Overestimate parameter function pointers from body-less functions");
  for (auto& node : callgraph->getNodes()) {
    // if the node has no body, we need to estimate potential callers via its parameters
    if (!node->getHasBody() && node->has<ASTNodeMetadata>()) {
      auto md = node->get<ASTNodeMetadata>()->getFunctionDecl();
      for (size_t i = 0; i < md->getNumParams(); i++) {
        const auto paramType = md->getParamDecl(i)->getType();
        const clang::FunctionProtoType* protoType = nullptr;
        // The class of a pointer to member function, nullptr for an ordinary function pointer
        const clang::CXXRecordDecl* memberOf = nullptr;
        if (paramType->isPointerType()) {
          protoType = paramType->getPointeeType()
                          .getDesugaredType(md->getASTContext())
                          .IgnoreParens()
                          ->getAs<clang::FunctionProtoType>();
        } else if (const auto* memberPointer = paramType->getAs<clang::MemberPointerType>();
                   memberPointer && memberPointer->isMemberFunctionPointer()) {
          protoType = memberPointer->getPointeeType()
                          .getDesugaredType(md->getASTContext())
                          .IgnoreParens()
                          ->getAs<clang::FunctionProtoType>();
          memberOf = memberPointer->getMostRecentCXXRecordDecl();
        }
        if (!protoType) {
          continue;
        }

        metacg::MCGLogger::logTrace("The Node: {} has a pointer to a {}function as its {}th param",
                                    node->getFunctionName(), memberOf ? "member " : "", i);
        auto& mightCall = node->getOrCreate<AllAliasMetadata>().mightCall;
        for (const auto& signature : cgcollector2::getCalleeSignatures(protoType, memberOf)) {
          if (std::find(mightCall.begin(), mightCall.end(), signature) == mightCall.end()) {
            mightCall.push_back(signature);
          }
        }
      }
    }
  }

  // only if we got told this is the only file, we add the edges now
  // otherwise the edges need to be added once merges have been completed
  if (!standalone) {
    return;
  }

  metacg::MCGLogger::logInfo("Interfunction overestimation begins");
  // For all nodes, get the signature of a possible call target and add all functions with same signature as edges
  for (auto& node : callgraph->getNodes()) {
    metacg::MCGLogger::logTrace("Estimating for node {}", node->getFunctionName());
    if (node->has<AllAliasMetadata>()) {
      for (const auto& pCallTarget : node->get<AllAliasMetadata>()->mightCall) {
        std::ostringstream stream;
        stream << pCallTarget;
        metacg::MCGLogger::logDebug("Node: {} might call: {} ", node->getFunctionName(), stream.str());
        if (signatureToNodeIdMap.find(pCallTarget) == signatureToNodeIdMap.end()) {
          metacg::MCGLogger::logDebug("No function with matching signature found");
          continue;
        }
        for (const auto& id : signatureToNodeIdMap.at(pCallTarget)) {
          metacg::MCGLogger::logDebug("Found function with matching signature: {}",
                                      callgraph->getNode(id)->getFunctionName());
          // An edge that already exists keeps its call type
          if (callgraph->addEdge(node->getId(), id)) {
            callgraph->addEdgeMetaData({node->getId(), id},
                                       std::make_unique<metacg::CallTypeMD>(metacg::CallType::INDIRECT));
          }
        }
      }
    }
  }
}

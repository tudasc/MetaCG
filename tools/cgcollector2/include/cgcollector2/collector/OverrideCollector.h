/**
 * File: OverrideCollector.h
 * License: Part of the MetaCG project. Licensed under BSD 3 clause license. See LICENSE.txt file at
 * https://github.com/tudasc/metacg/LICENSE.txt
 */

#ifndef CGCOLLECTOR2_OVERRIDECOLLECTOR_H
#define CGCOLLECTOR2_OVERRIDECOLLECTOR_H

#include "cgcollector2/interface/CGC2Plugin.h"
#include "cgcollector2/metadata/internal/ASTNodeMetadata.h"
#include "metacg/metadata/OverrideMD.h"

#include <clang/AST/Mangle.h>

#include <algorithm>

struct OverrideCollector : public cgcollector2::Plugin {
  /**
   * Returns mangled names for all named decls, including Ctor/Dtor.
   */
  static std::vector<std::string> getMangledName(clang::NamedDecl const* const nd) {
    if (!nd) {
      llvm::errs() << "NamedDecl was nullptr\n";
      assert(nd && "NamedDecl and MangleContext must not be nullptr");
      return {"__NO_NAME__"};
    }
    clang::ASTNameGenerator NG(nd->getASTContext());

    if (llvm::isa<clang::CXXRecordDecl>(nd) || llvm::isa<clang::CXXMethodDecl>(nd) ||
        llvm::isa<clang::ObjCInterfaceDecl>(nd) || llvm::isa<clang::ObjCImplementationDecl>(nd)) {
      return NG.getAllManglings(nd);
    }
    return {NG.getName(nd)};
  }

  virtual void computeForGraph(metacg::Callgraph* const cg) {
    for (auto& node : cg->getNodes()) {
      if (!node->has<ASTNodeMetadata>()) {
        // Nodes representing function pointers (--alias-model=No) have no function declaration and never override
        // anything
        continue;
      }
      auto decl = node->get<ASTNodeMetadata>()->getFunctionDecl();

      if (auto MD = llvm::dyn_cast<clang::CXXMethodDecl>(decl); !MD || !MD->isVirtual()) {
        continue;
      }

      auto MD = llvm::cast<clang::CXXMethodDecl>(decl);

      addOverrides(*cg, *node, MD);
    }
  }

  std::string getPluginName() const final { return "OverrideCollector"; }

  virtual ~OverrideCollector() = default;

 private:
  static void addOverrides(metacg::Callgraph& cg, metacg::CgNode& node, const clang::CXXMethodDecl* MD) {
    // multiple inheritance causes multiple entries in overriden_methods
    // hierarchical overridden methods does not show up here
    for (auto om : MD->overridden_methods()) {
      bool hasNode = false;
      for (auto& nodeName : getMangledName(om)) {
        const auto& nodesWithMatchingName = cg.getAllNodesWithName(nodeName);
        assert(nodesWithMatchingName.size() <= 1 && "We currently only validated this for collision free names");
        if (nodesWithMatchingName.empty()) {
          continue;
        }
        hasNode = true;
        const auto omNode = cg.getNode(nodesWithMatchingName[0]);
        auto& overrides = node.getOrCreate<metacg::OverrideMD>().overrides;
        if (std::find(overrides.begin(), overrides.end(), omNode->getId()) != overrides.end()) {
          continue;  // Reached before through another base class
        }
        overrides.push_back(omNode->getId());
        omNode->getOrCreate<metacg::OverrideMD>().overriddenBy.push_back(node.getId());
      }
      if (!hasNode) {
        // Not every function is captured, e.g. implicit destructors get a node only if a call to them is found.
        // Continue with the functions it overrides, so the override chain is not interrupted
        metacg::MCGLogger::logDebug("{} overrides {}, which has no node", node.getFunctionName(),
                                    om->getQualifiedNameAsString());
        addOverrides(cg, node, om);
      }
    }
  }
};

#endif  // CGCOLLECTOR2_OVERRIDECOLLECTOR_H

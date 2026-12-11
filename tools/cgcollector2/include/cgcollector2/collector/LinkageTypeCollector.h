/**
 * File: LinkageTypeCollector.h
 * License: Part of the MetaCG project. Licensed under BSD 3 clause license. See LICENSE.txt file at
 * https://github.com/tudasc/metacg/LICENSE.txt
 */
#ifndef CGCOLLECTOR2_LINKAGETYPECOLLECTOR_H
#define CGCOLLECTOR2_LINKAGETYPECOLLECTOR_H

#include "cgcollector2/interface/CGC2Plugin.h"
#include "metacg/metadata/LinkageTypeMD.h"

#include <clang/AST/Attr.h>
#include <clang/AST/Decl.h>
#include <clang/AST/DeclCXX.h>

/**
 * Collects whether a function is marked extern, static, inline and/or weak, and whether it is externally visible.
 * Clang keeps a specifier only on the declaration it is written on, so all declarations visible in the current
 * translation unit are checked.
 * The visibility is the linkage computed by clang, so it also covers functions with internal or no linkage that are
 * not marked static (e.g. functions in anonymous namespaces or template instantiations with local types).
 */
struct LinkageTypeCollector : cgcollector2::Plugin {
  std::unique_ptr<metacg::MetaData> computeForDecl(const clang::FunctionDecl* const functionDecl) override {
    auto result = std::make_unique<metacg::LinkageTypeMD>();
    result->externallyVisible = functionDecl->isExternallyVisible();
    // A static member function is static in the class sense, its linkage is not internal
    const bool isMember = llvm::isa<clang::CXXMethodDecl>(functionDecl);

    for (const clang::FunctionDecl* redecl : functionDecl->redecls()) {
      switch (redecl->getStorageClass()) {
        case clang::SC_Extern:
        case clang::SC_PrivateExtern:
          result->markedExtern = true;
          break;
        case clang::SC_Static:
          result->markedStatic |= !isMember;
          break;
        default:
          break;
      }
      result->markedInline |= redecl->isInlineSpecified();
      // Covers __attribute__((weak)) and #pragma weak, which clang attaches as an implicit WeakAttr
      result->markedWeak |= redecl->hasAttr<clang::WeakAttr>();
    }
    return result;
  }

  std::string getPluginName() const override { return "LinkageTypeCollector"; }

  LinkageTypeCollector() = default;
};

#endif  // CGCOLLECTOR2_LINKAGETYPECOLLECTOR_H

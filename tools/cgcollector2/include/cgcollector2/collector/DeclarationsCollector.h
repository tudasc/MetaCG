/**
 * File: DeclarationsCollector.h
 * License: Part of the MetaCG project. Licensed under BSD 3 clause license. See LICENSE.txt file at
 * https://github.com/tudasc/metacg/LICENSE.txt
 */
#ifndef CGCOLLECTOR2_DECLARATIONSCOLLECTOR_H
#define CGCOLLECTOR2_DECLARATIONSCOLLECTOR_H

#include "cgcollector2/interface/CGC2Plugin.h"
#include "metacg/metadata/DeclarationsMD.h"

#include <clang/AST/ASTContext.h>
#include <clang/AST/Decl.h>
#include <clang/Basic/SourceManager.h>

/**
 * Collects the file and line of every declaration of a function, including its definition.
 * Only the declarations visible in the current translation unit are found; merging the graphs unites them.
 */
struct DeclarationsCollector : cgcollector2::Plugin {
  std::unique_ptr<metacg::MetaData> computeForDecl(const clang::FunctionDecl* const functionDecl) override {
    auto result = std::make_unique<metacg::DeclarationsMD>();
    const auto& sm = functionDecl->getASTContext().getSourceManager();

    for (const clang::FunctionDecl* redecl : functionDecl->redecls()) {
      // Implicit declarations (builtins, implicit special members) are not written down anywhere
      if (redecl->isImplicit()) {
        continue;
      }
      const auto location = redecl->getLocation();
      if (location.isInvalid()) {
        continue;
      }
      // For declarations produced by a macro, report where the macro is used
      const auto fileLocation = sm.getFileLoc(location);
      const auto fileEntry = sm.getFileEntryRefForID(sm.getFileID(fileLocation));
      if (!fileEntry) {
        continue;
      }
      result->locations.insert({fileEntry->getName().str(), sm.getSpellingLineNumber(fileLocation)});
    }
    return result;
  }

  std::string getPluginName() const override { return "DeclarationsCollector"; }

  DeclarationsCollector() = default;
};

#endif  // CGCOLLECTOR2_DECLARATIONSCOLLECTOR_H

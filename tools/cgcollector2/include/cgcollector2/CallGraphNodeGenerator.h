/**
 * File: CallGraphNodeGenerator.h
 * License: Part of the MetaCG project. Licensed under BSD 3 clause license. See LICENSE.txt file at
 * https://github.com/tudasc/metacg/LICENSE.txt
 */

#ifndef CGCOLLECTOR_CALLGRAPHNODEGENERATOR_H
#define CGCOLLECTOR_CALLGRAPHNODEGENERATOR_H

#include <clang/AST/Decl.h>
#include <clang/AST/Expr.h>
#include <clang/AST/RecursiveASTVisitor.h>
#include <clang/Sema/Sema.h>
#include <llvm/ADT/DenseMap.h>
#include <llvm/ADT/GraphTraits.h>
#include <llvm/ADT/STLExtras.h>
#include <llvm/ADT/SetVector.h>
#include <llvm/ADT/SmallVector.h>

#include "SharedDefs.h"
#include <metacg/Callgraph.h>
#include <metacg/metadata/CallTypeMD.h>

#include <memory>
#include <unordered_map>
#include <unordered_set>

/// The AST-based call graph.
///
/// The call graph extends itself with the given declarations by implementing
/// the recursive AST visitor, which constructs the graph by visiting the given
/// declarations.

class CallGraphNodeGenerator : public clang::RecursiveASTVisitor<CallGraphNodeGenerator> {
 public:
  CallGraphNodeGenerator(metacg::Callgraph* cg, bool captureCtorDtor, bool captureNewDelete, bool captureImplicits,
                         bool inferCtorsDtors, bool standalone, AliasAnalysisLevel level, clang::Sema* sema = nullptr)
      : callgraph(cg),
        captureCtorsDtors(captureCtorDtor),
        captureNewDelete(captureNewDelete),
        captureImplicits(captureImplicits),
        inferCtorsDtors(inferCtorsDtors),
        standalone(standalone),
        level(level),
        sema(sema){};

  CallGraphNodeGenerator() = delete;

  ~CallGraphNodeGenerator() = default;

  /// As we can not get the parent function from a call expr (and we need it, because parent calls child)
  /// we use this to remember the parent function while we traverse its body
  bool TraverseFunctionDecl(clang::FunctionDecl* D);

  bool TraverseCXXMethodDecl(clang::CXXMethodDecl* MD);

  bool TraverseFunctionTemplateDecl(clang::FunctionTemplateDecl* D);

  bool TraverseClassTemplateDecl(clang::ClassTemplateDecl* D);

  bool TraverseCXXConstructorDecl(clang::CXXConstructorDecl* D);

  bool TraverseCXXDestructorDecl(clang::CXXDestructorDecl* D);

  /// We need to overwrite TraverseStmt in case we find a CallExpr to a left over uninstantiated template part
  /// As there is no TraverseExpr this is the cleanest way
  bool TraverseStmt(clang::Stmt* S, DataRecursionQueue* Queue = nullptr);

  bool VisitFunctionDecl(clang::FunctionDecl* FD);

  bool VisitCallExpr(clang::CallExpr* E);

  bool VisitCXXDestructorDecl(clang::CXXDestructorDecl* DD);

  bool VisitCXXConstructExpr(clang::CXXConstructExpr* CE);

  bool VisitCXXInheritedCtorInitExpr(clang::CXXInheritedCtorInitExpr* E);

  bool VisitVarDecl(clang::VarDecl* VD);

  bool VisitCXXDeleteExpr(clang::CXXDeleteExpr* DE);

  bool VisitCXXBindTemporaryExpr(clang::CXXBindTemporaryExpr* CXXBTE);

  bool shouldVisitTemplateInstantiations() const { return true; }

  bool shouldWalkTypesOfTypeLocs() const { return true; }

  bool shouldVisitImplicitCode() const { return true; }

  bool shouldVisitLambdaBody() const { return true; }

 private:
  /// Adds an edge from topLevelFD to Child and attaches the call type to it.
  /// An edge only holds one call type. If topLevelFD calls Child in multiple ways, VIRTUAL takes precedence, as the
  /// call may then also reach the functions overriding Child. Otherwise, the first call type is kept.
  void addEdge(clang::Decl* Child, metacg::CallType callType = metacg::CallType::DIRECT);

  void addFunctionPointerAsEntity(clang::Decl* D);

  void addOverestimationData(clang::Decl* D);

  void addNode(const clang::FunctionDecl* D);

  /// Records in the AllAliasMetadata of topLevelFD that it calls through a pointer to a function of the given type.
  /// @param memberOf the class of a pointer to member function, nullptr for an ordinary function pointer
  void addPointerMetadata(const clang::FunctionType* calleeType, const clang::CXXRecordDecl* memberOf);

  /// Substitutes the template arguments of topLevelFD into an expression clang left uninstantiated and traverses the
  /// result, so calls inside it point to the instantiated callees.
  bool traverseUninstantiatedExpr(clang::Expr* E);

  /// Determine if a declaration should be included in the graph.
  bool shouldIncludeFunction(const clang::Decl* D) const;

  metacg::Callgraph* callgraph;
  bool captureCtorsDtors{false};
  bool captureNewDelete{false};
  bool captureImplicits{false};
  bool inferCtorsDtors{false};
  bool standalone{false};
  AliasAnalysisLevel level = No;
  std::unordered_set<void*> traversedTemplates{};
  clang::Sema* sema = nullptr;

  /// The Edge Gen Variables
  clang::FunctionDecl* topLevelFD = nullptr;

  /// Strips all levels of pointers, references and member pointers from the given type.
  /// @param memberOf if not nullptr, set to the class of the innermost pointer to member function, or nullptr if there
  ///                 is none
  clang::QualType getFinalPointee(clang::QualType pointerType, const clang::CXXRecordDecl** memberOf = nullptr);
};

#endif  // CGCOLLECTOR_CALLGRAPHNODEGENERATOR_H

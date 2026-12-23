/**
 * File: CallGraphNodeGenerator.cpp
 * License: Part of the MetaCG project. Licensed under BSD 3 clause license. See LICENSE.txt file at
 * https://github.com/tudasc/metacg/LICENSE.txt
 */

#include "cgcollector2/CallGraphNodeGenerator.h"
#include "cgcollector2/FunctionSignatureUtil.h"
#include "cgcollector2/metadata/exported/AllAliasMetadata.h"
#include "cgcollector2/metadata/exported/FunctionSignatureMetadata.h"
#include "cgcollector2/metadata/internal/ASTNodeMetadata.h"
#include "metacg/LoggerUtil.h"
#include "metacg/metadata/CallTypeMD.h"
#include "metacg/metadata/OverrideMD.h"

#include <clang/AST/Decl.h>
#include <clang/AST/DeclBase.h>
#include <clang/AST/Expr.h>
#include <clang/AST/Mangle.h>
#include <clang/Basic/IdentifierTable.h>
#include <clang/Basic/LLVM.h>
#include <clang/Sema/Template.h>
#include <llvm/Support/Casting.h>
#include <llvm/Support/Compiler.h>
#include <llvm/Support/GraphWriter.h>
#if LLVM_VERSION_MAJOR > 10
#include <clang/AST/ParentMapContext.h>
#endif
#if LLVM_VERSION_MAJOR >= 17
#include <clang/Sema/EnterExpressionEvaluationContext.h>
#endif

#include <cassert>

using namespace clang;

[[nodiscard]] inline bool starts_with(llvm::StringRef Str, llvm::StringRef Prefix) {
#if LLVM_VERSION_MAJOR < 17
  return Str.startswith(Prefix);
#else
  return Str.starts_with(Prefix);
#endif
}

inline bool ends_with(std::string const& value, std::string const& ending) {
  if (ending.size() > value.size()) {
    return false;
  }
  return std::equal(ending.rbegin(), ending.rend(), value.rbegin());
}

std::vector<std::string> getMangledNames(clang::Decl const* const nd) {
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

/// Instantiating a class template instantiates the declarations of all its members, but their definitions only when
/// they are used. Such a declaration exists in the translation unit although nothing in it refers to the function.
/// The same holds for declarations of function template specializations that are never used.
/// They carry no information: they have no callees and no callers here, and their signature may not even be known yet
/// (a return type of `auto` is only deduced when the definition is instantiated). Every translation unit that uses the
/// function instantiates it and creates the node there.
static bool isUnusedImplicitInstantiation(const clang::FunctionDecl* FD) {
  if (FD->getTemplateSpecializationKind() != clang::TSK_ImplicitInstantiation) {
    // Ordinary functions, explicit specializations and explicit instantiations (also `extern template`) are kept
    return false;
  }
  if (FD->isDefined()) {
    // The definition was instantiated, so the function is used in this translation unit
    return false;
  }
  if (FD->isReferenced() || FD->isUsed(/*CheckUsedAttr=*/false)) {
    // Referenced, possibly only in an unevaluated context (decltype, requires, ...)
    return false;
  }
  if (const auto* MD = dyn_cast<CXXMethodDecl>(FD); MD && MD->isVirtual()) {
    // Virtual functions may be reached through calls of the functions they override, keep them for the override data
    return false;
  }
  return true;
}

bool CallGraphNodeGenerator::TraverseFunctionDecl(clang::FunctionDecl* D) {
  metacg::MCGLogger::logTrace("{} {}", __FUNCTION__, (void*)D);
  // If function is ignored or gets no node, we don't need to traverse its content.
  // Traversing it would attribute calls found in it (e.g. in its noexcept-spec) to a node that does not exist
  if (!shouldIncludeFunction(D) || isUnusedImplicitInstantiation(D)) {
    return true;
  }
  auto oldFd = topLevelFD;
  topLevelFD = D;
  bool const retval = RecursiveASTVisitor::TraverseFunctionDecl(D);
  topLevelFD = oldFd;
  return retval;
}

bool CallGraphNodeGenerator::TraverseCXXMethodDecl(clang::CXXMethodDecl* MD) {
  metacg::MCGLogger::logTrace("{} {}", __FUNCTION__, (void*)MD);
  // If function is ignored or gets no node, we don't need to traverse its content.
  // Traversing it would attribute calls found in it (e.g. in its noexcept-spec) to a node that does not exist
  if (!shouldIncludeFunction(MD) || isUnusedImplicitInstantiation(MD)) {
    return true;
  }
  auto oldFd = topLevelFD;
  topLevelFD = MD;
  bool const retval = RecursiveASTVisitor::TraverseCXXMethodDecl(MD);
  topLevelFD = oldFd;
  return retval;
}

bool CallGraphNodeGenerator::TraverseCXXConstructorDecl(clang::CXXConstructorDecl* D) {
  metacg::MCGLogger::logTrace("{} {}", __FUNCTION__, (void*)D);
  // If function is ignored or gets no node, we don't need to traverse its content.
  // Traversing it would attribute calls found in it (e.g. in its noexcept-spec) to a node that does not exist
  if (!shouldIncludeFunction(D) || isUnusedImplicitInstantiation(D)) {
    return true;
  }
  auto oldFd = topLevelFD;
  topLevelFD = D;
  bool const retval = RecursiveASTVisitor::TraverseCXXConstructorDecl(D);
  topLevelFD = oldFd;
  return retval;
}

bool CallGraphNodeGenerator::TraverseCXXDestructorDecl(clang::CXXDestructorDecl* D) {
  metacg::MCGLogger::logTrace("{} {}", __FUNCTION__, (void*)D);
  // If function is ignored or gets no node, we don't need to traverse its content.
  // Traversing it would attribute calls found in it (e.g. in its noexcept-spec) to a node that does not exist
  if (!shouldIncludeFunction(D) || isUnusedImplicitInstantiation(D)) {
    return true;
  }
  auto oldFd = topLevelFD;
  topLevelFD = D;
  bool const retval = RecursiveASTVisitor::TraverseCXXDestructorDecl(D);
  topLevelFD = oldFd;
  return retval;
}

bool CallGraphNodeGenerator::TraverseFunctionTemplateDecl(clang::FunctionTemplateDecl* D) {
  metacg::MCGLogger::logTrace("{} {}", __FUNCTION__, (void*)D);
  // We do not traverse the uninstantiated function template description, but only their specializations, so calls
  // inside them get attributed to the instantiated function. Uninstantiated templates therefore do not show up at all
  for (clang::FunctionDecl* const f : D->specializations()) {
    if (f->getTemplateSpecializationKind() == clang::TSK_ExplicitSpecialization) {
      continue;  // Explicit specializations are regular decls in their decl context and are traversed from there
    }
    if (!shouldIncludeFunction(f)) {
      continue;
    }
    if (traversedTemplates.find(f) == traversedTemplates.end()) {
      traversedTemplates.insert(f);  // Stop infinite recursion
      // Dispatches to TraverseFunctionDecl / TraverseCXXMethodDecl / ..., which add the node and set topLevelFD
      if (!TraverseDecl(f)) {
        return false;
      }
    }
  }

  // We abort traversal of the template-function after traversing all specializations
  // I don't think an uninstantiated template-function has any information left after this
  return true;  // high cuts: RecursiveASTVisitor::TraverseFunctionTemplateDecl(D);
}

bool CallGraphNodeGenerator::TraverseClassTemplateDecl(clang::ClassTemplateDecl* D) {
  metacg::MCGLogger::logTrace("{} {}", __FUNCTION__, (void*)D);
  // We do not traverse the uninstantiated class template description, but only their specializations
  for (clang::ClassTemplateSpecializationDecl* const c : D->specializations()) {
    if (isa<clang::ClassTemplatePartialSpecializationDecl>(c)) {
      continue;  // Don't traverse partially specialized templates ?
    }
    if (traversedTemplates.find(c) == traversedTemplates.end()) {
      traversedTemplates.insert(c);  // Stop infinite recursion
      RecursiveASTVisitor::TraverseCXXRecordDecl(c);
    }
  }
  // We abort traversal of the template-class after traversing all specializations
  // I don't think an uninstantiated template-class has any information left after this
  return true;  // high cuts: RecursiveASTVisitor::TraverseClassTemplateDecl(D);
}

bool CallGraphNodeGenerator::TraverseStmt(clang::Stmt* S, DataRecursionQueue* Queue) {
  // If we find any expression, that is inside a function but not fully instantiated, we need to resolve it with Sema
  if (auto* E = dyn_cast_or_null<Expr>(S); E && topLevelFD && E->isInstantiationDependent()) {
    // As we traverse top-down, E is the root of this uninstantiated part.
    // Resolve it against the template arguments of topLevelFD.
    return traverseUninstantiatedExpr(E);
  }
  return RecursiveASTVisitor::TraverseStmt(S, Queue);
}

#if LLVM_VERSION_MAJOR >= 15
// Simplified version of the private Sema::addInstantiatedParametersToScope: Maps the parameters of the pattern to the
// ones of the instantiation, so references to them can be substituted.
// Returns false if the parameters of the instantiation do not line up with the ones of the pattern.
static bool addInstantiatedParametersToScope(Sema& sema, FunctionDecl* function, const FunctionDecl* pattern,
                                             const MultiLevelTemplateArgumentList& templateArgs,
                                             LocalInstantiationScope& scope) {
  const unsigned numPatternParams = pattern->getNumParams();
  const unsigned numParams = function->getNumParams();
  unsigned paramIdx = 0;

  for (unsigned patternParamIdx = 0; patternParamIdx < numPatternParams; ++patternParamIdx) {
    const ParmVarDecl* patternParam = pattern->getParamDecl(patternParamIdx);
    if (!patternParam->isParameterPack()) {
      if (paramIdx >= numParams) {
        return false;
      }
      scope.InstantiatedLocal(patternParam, function->getParamDecl(paramIdx++));
      continue;
    }

    // Ask Sema how many arguments the pack expands to for these template arguments, so multiple packs work as well
    const auto packSize = sema.getNumArgumentsInExpansion(patternParam->getType(), templateArgs);
    if (!packSize || numParams - paramIdx < *packSize) {
      return false;
    }
    scope.MakeInstantiatedLocalArgPack(patternParam);
    for (const unsigned packEnd = paramIdx + *packSize; paramIdx < packEnd; ++paramIdx) {
      scope.InstantiatedLocalPackArg(patternParam, function->getParamDecl(paramIdx));
    }
  }
  return paramIdx == numParams;
}
#endif

bool CallGraphNodeGenerator::traverseUninstantiatedExpr(clang::Expr* E) {
#if LLVM_VERSION_MAJOR >= 15

  const FunctionDecl* pattern = topLevelFD->getTemplateInstantiationPattern(false);
  if (!sema) {
    metacg::MCGLogger::logDebug("Sema is unavailable for this run");
    return true;
  }

  if (!pattern) {
    metacg::MCGLogger::logDebug(
        "Can not find original template description for {}. Left uninstantiated in expression {}, skipping it",
        topLevelFD->getNameAsString(), (void*)E);
    return true;
  }

  // Collect the template initialization args
#if LLVM_VERSION_MAJOR >= 18
  const MultiLevelTemplateArgumentList templateArgs = sema->getTemplateInstantiationArgs(
      topLevelFD,  // D: decl we compute template args for
      nullptr,     // DC: use topLevelFD's own decl context
      false,       // Final: keep the type sugar of the substituted arguments
      {},          // Innermost: no explicit innermost args, take them from topLevelFD's specialization info
      true,        // RelativeToPrimary: compute the arguments relative to the primary template
      nullptr,     // Pattern: let clang look up the template pattern of topLevelFD itself
      true);       // ForConstraintInstantiation: also walk through generic lambdas and enclosing class templates
#elif LLVM_VERSION_MAJOR >= 16
  const MultiLevelTemplateArgumentList templateArgs = sema->getTemplateInstantiationArgs(
      topLevelFD,  // D: decl we compute template args for
      false,       // Final: keep the type sugar of the substituted arguments
      nullptr,     // Innermost: no explicit innermost args, take them from topLevelFD's specialization info
      true,        // RelativeToPrimary: compute the arguments relative to the primary template
      nullptr,     // Pattern: let clang look up the template pattern of topLevelFD itself
      true);       // ForConstraintInstantiation: also walk through generic lambdas and enclosing class templates
#else
  const MultiLevelTemplateArgumentList templateArgs = sema->getTemplateInstantiationArgs(
      topLevelFD,  // D: decl we compute template args for
      nullptr,     // Innermost: no explicit innermost args, take them from topLevelFD's specialization info
      true,        // RelativeToPrimary: compute the arguments relative to the primary template
      nullptr);    // Pattern: let clang look up the template pattern of topLevelFD itself
#endif

  ExprResult substituted = ExprError();
  // AFAICT one communicates with SEMA via RAII constructor-destructor states
  {
    // Save the old Sema context from the current topLevel FD
    // This will be restored to the whatever scope we need once the stack object is destroyed
    Sema::ContextRAII savedContext(*sema, topLevelFD);

    // Set up the SEMA RAII constructs for the substituion
    LocalInstantiationScope scope(*sema);
    EnterExpressionEvaluationContext unevaluated(*sema, Sema::ExpressionEvaluationContext::Unevaluated);
    Sema::InstantiatingTemplate inst(*sema, E->getBeginLoc(), topLevelFD);
    Sema::SFINAETrap trap(*sema);

    if (!inst.isInvalid() && addInstantiatedParametersToScope(*sema, topLevelFD, pattern, templateArgs, scope)) {
      substituted = sema->SubstExpr(E, templateArgs);
    }

    if (substituted.isInvalid() || trap.hasErrorOccurred() || !substituted.get() ||
        substituted.get()->isInstantiationDependent()) {
      // The expression is ill-formed for these template arguments (e.g. an unsatisfied requirement), so it can not call
      // anything
      metacg::MCGLogger::logDebug(
          "Uninstantiated expression {} inside {} ({}) is not resolvable for its template arguments", (void*)E,
          topLevelFD->getNameAsString(), (void*)topLevelFD);
      return true;
    }
  }

  metacg::MCGLogger::logDebug("Resolved uninstantiated expression {} inside {} ({}) to {}", (void*)E,
                              topLevelFD->getNameAsString(), (void*)topLevelFD, (void*)substituted.get());
  // Continue traversing the fully substituted statement as normal
  return RecursiveASTVisitor::TraverseStmt(substituted.get());
#else
  metacg::MCGLogger::logDebug(
      "Can not resolve uninstantiated expression {} inside {} ({}) with this LLVM version, skipping it", (void*)E,
      topLevelFD->getNameAsString(), (void*)topLevelFD);
  return true;
#endif
}

bool CallGraphNodeGenerator::shouldIncludeFunction(const Decl* D) const {
  assert(D);
  if (isa<CXXDeductionGuideDecl>(D)) {
      return false;  // CTAD-only, never emitted, cannot be mangled
  }
  // NOTE: It could make sense to check here that only FunctionDecls are included. Right now this function also returns
  // true for VarDecls/ParmVarDecls that are called because they contain a function pointer
  if (const auto* FD = dyn_cast<FunctionDecl>(D)) {
    // We skip function template definitions, as their semantics is
    // only determined when they are instantiated.
    if (FD->isDependentContext()) {
      // Node is context depended we dont capture;
      return false;
    }

    if (const auto* ND = dyn_cast<NamedDecl>(FD)) {
      if (!captureNewDelete &&
          (ends_with(ND->getDeclName().getAsString(), "new") || ends_with(ND->getDeclName().getAsString(), "new[]") ||
           ends_with(ND->getDeclName().getAsString(), "delete") ||
           ends_with(ND->getDeclName().getAsString(), "delete[]"))) {
        // The Node is a new or delete but we do not want to capture those
        return false;
      }
    }

    // if it is a constructor or destructor, and we don't capture those, return early
    if ((isa<CXXConstructorDecl>(D) || isa<CXXDestructorDecl>(D)) && !captureCtorsDtors) {
      // The Node is a Constructor or Destructor, but we do not want to capture
      return false;
    }

    // Check if we need to capture implicits
    if (FD->isImplicit() && !captureImplicits) {
      return false;
    }

    IdentifierInfo* II = FD->getIdentifier();
    // TODO not sure whether we want to include __inline marked functions
    if (II && starts_with(II->getName(), ("__inline"))) {
      return true;
    }
  } else {
    assert(false && "all nodes to check for graph inclusion should be function decls of some kind");
  }
  return true;
}

bool CallGraphNodeGenerator::VisitFunctionDecl(clang::FunctionDecl* FD) {
  metacg::MCGLogger::logTrace("{} {}", __FUNCTION__, (void*)FD);
  if (!shouldIncludeFunction(FD)) {
    return true;
  }

  if (isUnusedImplicitInstantiation(FD)) {
    metacg::MCGLogger::logTrace("Skipping unused implicit instantiation {}", FD->getNameAsString());
    return true;
  }

  if (!isa<NamedDecl>(FD)) {
    assert(false && "The current function decl is not named, this should not happen");
    return true;
  }

  addNode(FD);

  return true;
}

/// Checks whether calling the method on the given object selects the function to call at runtime.
/// This is not the case if the dynamic type of the object is known, e.g. for local variables or final classes.
/// @param object the object the method is called on, or a pointer to it
static bool isDispatchedVirtually(const clang::CXXMethodDecl* method, const clang::Expr* object,
                                  const clang::ASTContext& astCtx) {
  if (!method->isVirtual()) {
    return false;
  }
  const auto* devirtualized = method->getDevirtualizedMethod(object, astCtx.getLangOpts().AppleKext);
  // If the known target is an overrider, the edge to the statically named method does still not represent a direct call
  return !devirtualized || devirtualized->getCanonicalDecl() != method->getCanonicalDecl();
}

/// Determines the call type of a call expression with a direct callee. For calls of virtual functions, the direct
/// callee is only the statically named method.
static metacg::CallType getCallType(const clang::CallExpr* E) {
  const auto* method = dyn_cast<clang::CXXMethodDecl>(E->getDirectCallee());
  if (!method || !method->isVirtual()) {
    return metacg::CallType::DIRECT;
  }

  const clang::Expr* object = nullptr;
  if (const auto* memberExpr = dyn_cast<clang::MemberExpr>(E->getCallee()->IgnoreParens())) {
    if (memberExpr->hasQualifier()) {
      // A qualified call, e.g. obj->Base::foo(), calls exactly the named method
      return metacg::CallType::DIRECT;
    }
    object = memberExpr->getBase();
  } else if (isa<clang::CXXOperatorCallExpr>(E)) {
    // For overloaded operators, the object is passed as the first argument
    object = E->getArg(0);
  } else {
    // A call through a pointer to member function, e.g. (obj.*&A::foo)(), dispatches dynamically
    return metacg::CallType::VIRTUAL;
  }
  return isDispatchedVirtually(method, object, method->getASTContext()) ? metacg::CallType::VIRTUAL
                                                                        : metacg::CallType::DIRECT;
}

bool CallGraphNodeGenerator::VisitCallExpr(clang::CallExpr* E) {
  metacg::MCGLogger::logTrace("{} {}", __FUNCTION__, (void*)E);

  if (!topLevelFD) {
    metacg::MCGLogger::logDebug("We are not inside a function, no call edge to be drawn for call {}", (void*)E);
    return true;
  }

  if (E->isInstantiationDependent()) {
    // Usually resolved in TraverseStmt; if a substituted expression is still partly dependent
    metacg::MCGLogger::logDebug("Skipping uninstantiated call {} inside {} ({})", (void*)E,
                                topLevelFD->getNameAsString(), (void*)topLevelFD);
    return true;
  }

  if (E->getDirectCallee() != nullptr) {
    metacg::MCGLogger::logDebug("Handling direct call");
    const auto& directCallee = E->getDirectCallee();
    if (!shouldIncludeFunction(directCallee)) {
      return true;
    }
    addEdge(E->getDirectCallee(), getCallType(E));
  } else if (E->getCalleeDecl() != nullptr) {
    metacg::MCGLogger::logTrace(
        "There is no direct callee, but we can get some declaration this is going to be doable");
    auto nonDirectCallee = E->getCalleeDecl();
    // nonDirectCallee->dump();
    switch (level) {
      case No:
        addFunctionPointerAsEntity(nonDirectCallee);
        break;
      case All:
        addOverestimationData(nonDirectCallee);
        break;
      default:
        assert(false && "Alias Analysis level is corrupt");
        break;
    }
  } else if (E->getCallee()->getType()->isPointerType()) {
    // We got a callee which points to something"
    assert(E->getCallee()->getType()->isPointerType() && "Callee must point to a function we call");
    assert(E->getCallee()
               ->getType()
               ->getPointeeType()
               .getDesugaredType(topLevelFD->getASTContext())
               .IgnoreParens()
               ->isFunctionProtoType());
    auto prototype = clang::cast<clang::FunctionProtoType>(
        E->getCallee()->getType()->getPointeeType().getDesugaredType(topLevelFD->getASTContext()).IgnoreParens());
    addPointerMetadata(prototype, nullptr);
  } else if (const auto* ptrMemOp = dyn_cast<BinaryOperator>(E->getCallee()->IgnoreParens());
             ptrMemOp && ptrMemOp->isPtrMemOp()) {
    // A call through a pointer to member function that is not stored in a declaration, e.g. (obj.*getPtr())()
    const auto* memberPointerType = ptrMemOp->getRHS()->getType()->getAs<clang::MemberPointerType>();
    assert(memberPointerType && memberPointerType->isMemberFunctionPointer() &&
           "The right hand side of a called pointer to member operator must be a pointer to member function");
    addPointerMetadata(memberPointerType->getPointeeType()->castAs<clang::FunctionType>(),
                       memberPointerType->getMostRecentCXXRecordDecl());
  } else if (auto unresolvedLookupExpr = dyn_cast<UnresolvedLookupExpr>(E->getCallee())) {
    metacg::MCGLogger::logWarn("The callee {} is currently unresolvable, we do not handle this",
                               unresolvedLookupExpr->getName().getAsString());
    return true;
  } else if (isa<CXXPseudoDestructorExpr>(E->getCallee())) {
    // We are calling a destructor in a template, but instantiated the template with a primitive.
    // As primitives don't have a destructor this only looks like a call but is none
    return true;
  } else {
    metacg::MCGLogger::logWarn("Found unsupported call expression construct");
    if (E->getCallee()->getType()->isDependentType()) {
      assert(E->getCallee()->getType()->isDependentType() == E->getCallee()->isTypeDependent());
      metacg::MCGLogger::logWarn(
          "When calling from {} ({}) to {}, the callee type is uninstantiated and is supposed to be resolved later."
          "We should have handled this and this should not happen anymore.",
          topLevelFD->getNameAsString(), (void*)topLevelFD, (void*)E->getCallee());
      return true;
    }

    metacg::MCGLogger::logWarn(
        "Totally unknown case for {} -> {}",
        E->getSourceRange().printToString(topLevelFD->getASTContext().getSourceManager()),
        E->getCallee()->getSourceRange().printToString(topLevelFD->getASTContext().getSourceManager()));
    assert(false && "There are some other shenanigans going on with the callee");
  }
  return true;
}

bool CallGraphNodeGenerator::VisitCXXDestructorDecl(clang::CXXDestructorDecl* DD) {
  metacg::MCGLogger::logTrace("{} {}", __FUNCTION__, (void*)DD);
  if (!shouldIncludeFunction(DD) || !captureCtorsDtors) {
    return true;
  }

  const clang::CXXRecordDecl* ClassDecl = DD->getParent();
  if (ClassDecl == nullptr) {
    return true;
  }

  if (inferCtorsDtors) {
    // Check for base class destructors
    for (const auto& Base : ClassDecl->bases()) {
      const clang::CXXRecordDecl* BaseDecl = Base.getType()->getAsCXXRecordDecl();
      if (BaseDecl && BaseDecl->hasDefinition()) {
        if (clang::CXXDestructorDecl* BaseDestructor = BaseDecl->getDestructor()) {
          addEdge(BaseDestructor);
        }
      }
    }
    // Detect member variable destruction
    for (const clang::FieldDecl* Field : ClassDecl->fields()) {
      const clang::QualType FieldType = Field->getType();
      if (const clang::CXXRecordDecl* MemberClass = FieldType->getAsCXXRecordDecl()) {
        if (MemberClass->hasDefinition() && MemberClass->hasNonTrivialDestructor()) {
          if (clang::CXXDestructorDecl* MemberDestructor = MemberClass->getDestructor()) {
            addEdge(MemberDestructor);
          }
        }
      }
    }
  }
  return true;
}

bool CallGraphNodeGenerator::VisitCXXDeleteExpr(clang::CXXDeleteExpr* DE) {
  metacg::MCGLogger::logTrace("{} {}", __FUNCTION__, (void*)DE);
  assert(DE != nullptr);
  if (!captureCtorsDtors) {
    // We should ignore calls to a destructor via delete
    return true;
  }
  if (!topLevelFD) {
    metacg::MCGLogger::logDebug("We are not inside a function, no call edge to be drawn for delete expression {}",
                                (void*)DE);
    return true;
  }

  if (DE->getDestroyedType().isNull()) {
    assert(llvm::isa<DeclRefExpr>(*DE->child_begin()));
    assert(DE->getSourceRange().isValid());
    assert(topLevelFD != nullptr);
    metacg::MCGLogger::logWarn("Found a destruction of an unknown type");
    // We do not know the type that is to be destroyed, we skip this
    return true;
  }

  // We should capture calls to a destructor via delete

  const auto* DECxxDecl = DE->getDestroyedType()->getAsCXXRecordDecl();
  if (!DECxxDecl) {
    // Deleted type is not a record decl (for example a primitive type)
    return true;
  }

  if (!shouldIncludeFunction(DECxxDecl->getDestructor())) {
    // The destructor itself is not captured, so no call will be mapped
    return true;
  }

  // Deleting an array never dispatches dynamically, as its static and dynamic type have to be the same
  const bool isVirtualCall = !DE->isArrayForm() && isDispatchedVirtually(DECxxDecl->getDestructor(), DE->getArgument(),
                                                                         topLevelFD->getASTContext());
  addEdge(DECxxDecl->getDestructor(), isVirtualCall ? metacg::CallType::VIRTUAL : metacg::CallType::DIRECT);
  return true;
}

bool CallGraphNodeGenerator::VisitCXXConstructExpr(clang::CXXConstructExpr* CE) {
  metacg::MCGLogger::logTrace("{} {}", __FUNCTION__, (void*)CE);
  if (!topLevelFD) {
    metacg::MCGLogger::logDebug("We are not inside a function, no call edge to be drawn for construct expression {}",
                                (void*)CE);
    return true;
  }
  assert(CE->getConstructor() != nullptr);
  if (captureCtorsDtors) {
    // We should capture the call to a ConstructExpr
    if (!shouldIncludeFunction(CE->getConstructor())) {
      // The constructor itself is not captured, so no call will be mapped
      return true;
    }

    if (CE->isElidable()) {
      // We are interested in the constructor, but the construction is elided, so no call to the constructor will happen
      return true;
    }

    addEdge(CE->getConstructor());
  }
  return true;
}

// An inheriting constructor (`using Base::Base;`) calls the base class constructor through a CXXInheritedCtorInitExpr
// in its implicit base initializer.
bool CallGraphNodeGenerator::VisitCXXInheritedCtorInitExpr(clang::CXXInheritedCtorInitExpr* E) {
  metacg::MCGLogger::logTrace("{} {}", __FUNCTION__, (void*)E);
  if (!topLevelFD) {
    metacg::MCGLogger::logDebug(
        "We are not inside a function, no call edge to be drawn for inherited constructor init expression {}",
        (void*)E);
    return true;
  }
  assert(E->getConstructor() != nullptr);
  if (!captureCtorsDtors) {
    return true;
  }
  if (!shouldIncludeFunction(E->getConstructor())) {
    // The constructor itself is not captured, so no call will be mapped
    return true;
  }
  // An inherited constructor call is never elided, so unlike VisitCXXConstructExpr there is no isElidable check
  addEdge(E->getConstructor());
  return true;
}

// We need to visit the var decls and then filter for local CXXRecords as the underlying CXXConstructExpr does not allow
// us to access the storage kind
bool CallGraphNodeGenerator::VisitVarDecl(clang::VarDecl* VD) {
  metacg::MCGLogger::logTrace("{} {}", __FUNCTION__, (void*)VD);
  if (!inferCtorsDtors) {
    return true;
  }
  if (!topLevelFD) {
    // VardDecls can be outside of functions
    // e.g. the parameters of a requires-expression in a concept at namespace scope have local storage, but there is
    // no function we could attribute the destructor call to
    metacg::MCGLogger::logDebug("We are not inside a function, no destructor edge to be drawn for var decl {}",
                                (void*)VD);
    return true;
  }

  if (!VD->hasLocalStorage()) {
    return true;  // Only check local variables
  }

  if (const clang::CXXRecordDecl* RD = VD->getType()->getAsCXXRecordDecl()) {
    // TODO: Edges to trivial destructors are order dependent.
    //  Sema declares an implicit destructor lazily, so getDestructor() only returns it
    //  if something else in the TU needed it (e.g. a temporary of the same type).
    //  `C c;` alone yields no destructor edge, `C c; C{}.f();` does.
    //  Either skip trivial destructors RD->hasNonTrivialDestructor()
    //  or force the declaration (Sema::LookupDestructor) to make this consistent.
    //  The ground truth of the cxxRecordCalls tests :
    //  0006, 0008, 0014, 0016, 0018 and allCtorDtor 0010
    //  rely on the current wrong behavior.
    if (RD->hasDefinition()) {
      if (auto Dtor = RD->getDestructor()) {
        addEdge(Dtor);
      }
    }
  }
  return true;
}

bool CallGraphNodeGenerator::VisitCXXBindTemporaryExpr(clang::CXXBindTemporaryExpr* CXXBTE) {
  metacg::MCGLogger::logTrace("{} {}", __FUNCTION__, (void*)CXXBTE);
  if (!inferCtorsDtors) {
    return true;
  }
  if (!topLevelFD) {
    // e.g. a temporary in the initializer of a global variable, there is no function to attribute the call to
    metacg::MCGLogger::logDebug("We are not inside a function, no destructor edge to be drawn for temporary {}",
                                (void*)CXXBTE);
    return true;
  }

  // Use the destructor Sema resolved for the temporary instead of deriving it from the type: the temporary can be an
  // array of class type (e.g. the backing array of a std::initializer_list), which has no CXXRecordDecl itself.
  // Sema stores the destructor of the base element type in that case.
  const clang::CXXDestructorDecl* Dtor = CXXBTE->getTemporary()->getDestructor();
  if (!Dtor) {
    // e.g. temporaries in decltype operands are bound without a destructor
    metacg::MCGLogger::logDebug("No destructor recorded for temporary {}, no destructor edge to be drawn",
                                (void*)CXXBTE);
    return true;
  }
  addEdge(const_cast<clang::CXXDestructorDecl*>(Dtor));

  return true;
}

void CallGraphNodeGenerator::addNode(const clang::FunctionDecl* const D) {
  metacg::MCGLogger::logTrace("Adding node \"{}\" {} {}", D->getNameAsString(), (void*)topLevelFD,
                              col2str(getMangledNames(D), "(", ",", ")"));

  // Determine the file the function is declared in, used as the node's origin
  std::string origin;
  auto& astCtx = D->getASTContext();
  const auto fullSrcLoc = astCtx.getFullLoc(D->getLocation());

#if LLVM_VERSION_MAJOR < 18
  const auto fileEntry = fullSrcLoc.getFileEntry();
#else
  const auto fileEntry = fullSrcLoc.getFileEntryRef();
#endif

  if (fileEntry) {
    const auto fileName = fileEntry->getName();
    std::string fileNameStr = fileName.str();
    origin = fileNameStr;
  }

  for (auto& name : getMangledNames(D)) {
    // Add the function to the callgraph
    metacg::CgNode& node = callgraph->getOrInsertNode(name);
    node.setOrigin(origin);
    // This is so we overwrite if we ever find the body of a function after a predeclare
    node.setHasBody(D->hasBody());
    // Same for the origin: prefer the location of the definition over a predeclaration
    if (!node.getOrigin() || D->isThisDeclarationADefinition()) {
      node.setOrigin(origin);
    }
    if (auto cxxmethod = dyn_cast<CXXMethodDecl>(D); cxxmethod != nullptr && cxxmethod->isVirtual()) {
      node.getOrCreate<metacg::OverrideMD>();
    }
    node.getOrCreate<ASTNodeMetadata>().setFunctionDecl(D);
    if (!node.has<FunctionSignatureMetadata>()) {
      std::unique_ptr<FunctionSignatureMetadata> md = std::make_unique<FunctionSignatureMetadata>(!standalone);
      md->ownSignature = cgcollector2::getSignature(D);
      md->functionName = D->getQualifiedNameAsString();
      node.addMetaData(std::move(md));
    }
  }
}

void CallGraphNodeGenerator::addEdge(clang::Decl* Child, metacg::CallType callType) {
  assert(isa<clang::NamedDecl>(Child));
  assert(topLevelFD != nullptr);
  assert(Child != nullptr);
  metacg::MCGLogger::logDebug("Calling from: {} {} into {} {} ", topLevelFD->getNameAsString(), (void*)topLevelFD,
                              clang::cast<clang::NamedDecl>(Child)->getNameAsString(), (void*)Child);
  for (auto& parentName : getMangledNames(topLevelFD)) {
    for (auto& childName : getMangledNames(clang::cast<clang::NamedDecl>(Child))) {
      assert(callgraph->hasNode(parentName));
      if (!callgraph->hasNode(childName)) {
        assert(isa<FunctionDecl>(Child));
        // This can happen if we have an immediately invoked lambda,
        //  or infer a call to a destructor via a param variable declaration not referring to a definition
        //  FIXME: and other cases we do not understand.
        metacg::MCGLogger::logDebug(
            "The call from {} ({}) into {} ({}) was to a previously unobserved function, adding node on the fly",
            parentName, (void*)topLevelFD, clang::cast<clang::NamedDecl>(Child)->getNameAsString(), (void*)Child);
        addNode(cast<FunctionDecl>(Child));
      }
      assert(callgraph->hasNode(childName));
      // If parent calls child multiple times inside its body this will be true the second time
      // Fixme: This is probably not a good idea but works for now
      if (callgraph->existsAnyEdge(parentName, childName)) {
        // This is to silence warnings about existing edges
        if (callType != metacg::CallType::VIRTUAL) {
          continue;
        }
      } else {
        callgraph->addEdge(parentName, childName);
      }
      callgraph->addEdgeMetaData(*callgraph->getFirstNode(parentName), *callgraph->getFirstNode(childName),
                                 std::make_unique<metacg::CallTypeMD>(callType));
    }
  }
}

void CallGraphNodeGenerator::addFunctionPointerAsEntity(clang::Decl* D) {
  assert(clang::isa<clang::NamedDecl>(D));
  auto FP = clang::cast<clang::NamedDecl>(D);
  assert(!callgraph->hasNode(FP->getDeclName().getAsString()) && "non direct calls should not have a node allready");
  assert(getMangledNames(FP).size() == 1 && "Mangled names for non direct calls should be unique");
  callgraph->insert(getMangledNames(FP).at(0));
  addEdge(D, metacg::CallType::INDIRECT);
  assert(!clang::isa<clang::FunctionDecl>(D) &&
         "If this callee decl is a function we would have a direct callee available");
}

void CallGraphNodeGenerator::addOverestimationData(clang::Decl* nonDirectCallee) {
  assert(nonDirectCallee && "nonDirectCallee callee should not be nullptr");
  assert(clang::isa<clang::DeclaratorDecl>(nonDirectCallee) &&
         "Field and Var decls share this base class, if this failed, we have an unkown callee type");

  const clang::CXXRecordDecl* memberOf = nullptr;
  clang::QualType calleeType =
      getFinalPointee(clang::cast<clang::DeclaratorDecl>(nonDirectCallee)->getType(), &memberOf);
  const auto* functionType = calleeType->getAs<clang::FunctionType>();
  if (!functionType) {
    // It is unknown what type we are calling into,
    // this should only happen if we call into a templateType via implicit interface.
    metacg::MCGLogger::logDebug("The indirect callee {} in {} has no function type",
                                clang::cast<clang::NamedDecl>(nonDirectCallee)->getNameAsString(),
                                topLevelFD->getNameAsString());
    return;
  }
  addPointerMetadata(functionType, memberOf);
}

void CallGraphNodeGenerator::addPointerMetadata(const clang::FunctionType* calleeType,
                                                const clang::CXXRecordDecl* memberOf) {
  const auto signatures = cgcollector2::getCalleeSignatures(calleeType, memberOf);
  for (const auto& possibleName : getMangledNames(topLevelFD)) {
    assert(callgraph->getAllNodesWithName(possibleName).size() == 1 && "We currently only handle name-unique nodes");
    auto anyNodeID = callgraph->getAllNodesWithName(possibleName)[0];
    auto& md = callgraph->getNode(anyNodeID)->getOrCreate<AllAliasMetadata>(!standalone);
    for (const auto& signature : signatures) {
      if (std::find(md.mightCall.begin(), md.mightCall.end(), signature) == md.mightCall.end()) {
        md.mightCall.push_back(signature);
      }
    }
  }
}

clang::QualType CallGraphNodeGenerator::getFinalPointee(clang::QualType pointerType,
                                                        const clang::CXXRecordDecl** memberOf) {
  if (memberOf) {
    *memberOf = nullptr;
  }
  clang::QualType innermostPointer;
  clang::QualType finalType = pointerType.IgnoreParens().getCanonicalType().IgnoreParens();
  while (!finalType->getPointeeType().isNull()) {
    innermostPointer = finalType;
    finalType = finalType->getPointeeType().IgnoreParens().getCanonicalType().IgnoreParens();
  }
  // A pointer to member function points to a function type, which has no pointee, so it can only be the innermost
  // pointer. The function type itself does not know the class, so it has to be taken from the pointer.
  if (memberOf && !innermostPointer.isNull()) {
    if (const auto* memberPointer = innermostPointer->getAs<clang::MemberPointerType>();
        memberPointer && memberPointer->isMemberFunctionPointer()) {
      *memberOf = memberPointer->getMostRecentCXXRecordDecl();
    }
  }
  return finalType;
}

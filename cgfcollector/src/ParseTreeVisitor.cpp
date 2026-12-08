/**
 * File: ParseTreeVisitor.cpp
 * License: Part of the MetaCG project. Licensed under BSD 3 clause license. See LICENSE.txt file at
 * https://github.com/tudasc/metacg/LICENSE.txt
 */

#include "ParseTreeVisitor.h"
#include "Edge.h"
#include "FortranUtil.h"
#include "Procedure.h"
#include "metacg/LoggerUtil.h"
#include "spdlog/fmt/bundled/base.h"
#include <flang/Parser/parse-tree.h>
#include <flang/Semantics/symbol.h>

using namespace Fortran::parser;
using namespace Fortran::semantics;
using namespace Fortran::common;
using namespace metacg;

namespace metacg::cgfcollector {

template <typename Iterable, typename Extractor>
void ParseTreeVisitor::handleDummyArgs(const Iterable& items, Extractor extract) {
  const Symbol* currentProcedureSymbol = currentProcedures.back().symbol;

  auto it = std::find_if(procedures.begin(), procedures.end(),
                         [&](const Procedure& func) { return func.symbol == currentProcedureSymbol; });
  if (it == procedures.end())
    return;

  for (const auto& item : items) {
    if (const Symbol* symbol = extract(item)) {
      currentProcedures.back().addDummyArg(symbol);
      it->addDummyArg(symbol);
      varTracking->addTrackedVar({symbol, currentProcedureSymbol});
    }
  }
}

template <typename T>
void ParseTreeVisitor::handleFuncSubStmt(const T& stmt) {
  if (const Symbol* sym = std::get<Name>(stmt.t).symbol) {
    currentProcedures.emplace_back(sym, std::vector<Procedure::DummyArg>());
    procedures.emplace_back(sym, std::vector<Procedure::DummyArg>());
    // The origin of a function is its definition. It is set together with hasBody (see Post(ExecutionPart)).
    cg->getOrInsertNode(mangleSymbol(sym, underscoring), std::nullopt, false, false);

    MCGLogger::logDebug("Add node: {} ({}) ({})", mangleSymbol(sym, underscoring), getDetailsName(sym), fmt::ptr(sym));
  }
}

void ParseTreeVisitor::handleEndFuncSubStmt() {
  varTracking->handleTrackedVars(currentProcedures.back().symbol, edgeM);
  currentProcedures.pop_back();
}

void ParseTreeVisitor::postProcess() {
  // handle potential finalizers from procedure calls
  for (PotentialFinalizer pf : potentialFinalizers) {
    bool initialized = false;

    for (const Procedure& p : procedures) {
      if (!pf.isAPotentialInitSite(p.symbol))
        continue;
      if (pf.argPos >= p.dummyArgs.size())
        continue;

      const Procedure::DummyArg& arg = p.dummyArgs[pf.argPos];
      if (!arg.hasBeenInitialized)
        continue;
      if (!compareSymbols(arg.symbol, pf.var, CanonicalMode::ByType))
        continue;

      initialized = true;
      break;
    }

    if (initialized)
      edgeM->addEdgesForFinalizers(pf);
  }

  edgeM->uniquifyEdges();

  // add edges
  for (const Edge& edge : edges) {
    const CgNode& callerNode = cg->getOrInsertNode(edge.caller);
    const CgNode& calleeNode = cg->getOrInsertNode(edge.callee);

    cg->addEdge(callerNode, calleeNode);
  }

  // debug

  MCGLogger::logDebug("procedureOverwrites Map:");
  for (const auto& [key, values] : procedureOverwrites) {
    MCGLogger::logDebug("  Type: {} ({}) ({}), Name: {}", key.first ? key.first->name().ToString() : "nullptr",
                        getDetailsName(key.first), fmt::ptr(key.first), key.second);
    for (const Symbol* value : values) {
      MCGLogger::logDebug("    Overwrites: {} ({}) ({})", value->name(), getDetailsName(value), fmt::ptr(value));
    }
  }

  MCGLogger::logDebug("finalizers Map:");
  for (const auto& [key, values] : finalizers) {
    MCGLogger::logDebug("  Type: {} ({}) ({})", key->name(), getDetailsName(key), fmt::ptr(key));
    for (const Symbol* value : values) {
      MCGLogger::logDebug("    Finalizer: {} ({}) ({})", value->name(), getDetailsName(value), fmt::ptr(value));
    }
  }

  MCGLogger::logDebug("typeOperators Map:");
  for (const auto& [key, values] : typeOperators) {
    MCGLogger::logDebug("  Type: {} ({}) ({}), Operator: {}", key.first ? key.first->name().ToString() : "nullptr",
                        getDetailsName(key.first), fmt::ptr(key.first), key.second);
    for (const std::string& value : values) {
      MCGLogger::logDebug("    Binding name: {}", value);
    }
  }

  MCGLogger::logDebug("Type vector:");
  for (const auto& type : types) {
    MCGLogger::logDebug("  Type: {} ({}) ({})", type.typeSymbol->name(), getDetailsName(type.typeSymbol),
                        fmt::ptr(type.typeSymbol));
  }
}

// Visitor implementations

bool ParseTreeVisitor::Pre(const MainProgram& p) {
  inMainProgram = true;

  if (const auto& optionalProgramStmt = std::get<0>(p.t)) {
    Symbol* mainProgramSymbol = optionalProgramStmt->statement.v.symbol;
    if (!mainProgramSymbol)
      return true;

    const Symbol* currentProcedureSymbol =
        currentProcedures.emplace_back(mainProgramSymbol, std::vector<Procedure::DummyArg>()).symbol;
    // The origin is set together with hasBody (see Post(ExecutionPart)).
    cg->getOrInsertNode(mangleSymbol(currentProcedureSymbol, underscoring), std::nullopt, false, false);

    MCGLogger::logDebug("\nIn main program: {} ({}) ({})", mangleSymbol(currentProcedureSymbol, underscoring),
                        getDetailsName(currentProcedureSymbol), fmt::ptr(currentProcedureSymbol));
  }
  return true;
}

void ParseTreeVisitor::Post(const MainProgram&) {
  const Symbol* currentProcedureSymbol = currentProcedures.back().symbol;
  MCGLogger::logDebug("End main program: {} ({}) ({})", mangleSymbol(currentProcedureSymbol, underscoring),
                      getDetailsName(currentProcedureSymbol), fmt::ptr(currentProcedureSymbol));

  handleEndFuncSubStmt();

  inMainProgram = false;
}

bool ParseTreeVisitor::Pre(const FunctionSubprogram&) {
  inFunctionOrSubroutineSubProgram = true;
  return true;
}

void ParseTreeVisitor::Post(const FunctionSubprogram&) { inFunctionOrSubroutineSubProgram = false; }

bool ParseTreeVisitor::Pre(const SubroutineSubprogram&) {
  inFunctionOrSubroutineSubProgram = true;
  return true;
}

void ParseTreeVisitor::Post(const SubroutineSubprogram&) { inFunctionOrSubroutineSubProgram = false; }

void ParseTreeVisitor::Post(const ExecutionPart& e) {
  if (!inFunctionOrSubroutineSubProgram && !inMainProgram)
    return;

  CgNode* node = cg->getFirstNode(mangleSymbol(currentProcedures.back().symbol, underscoring));
  if (!node) {
    return;
  }

  // The origin of a function is its definition
  node->setHasBody(true);
  node->setOrigin(currentFileName);
}

void ParseTreeVisitor::Post(const EntryStmt& e) {
  const Name* name = &std::get<Name>(e.t);
  if (!name->symbol)
    return;

  MCGLogger::logDebug("Add Entry point: {} ({}) ({})", mangleSymbol(name->symbol, underscoring),
                      getDetailsName(name->symbol), fmt::ptr(name->symbol));

  // handle entry statement as normal procedure.
  cg->getOrInsertNode(mangleSymbol(name->symbol, underscoring), currentFileName, false, true);
}

void ParseTreeVisitor::Post(const FunctionStmt& f) {
  MCGLogger::logDebug("\nIn function: {} ({}) ({})", mangleSymbol(std::get<Name>(f.t).symbol, underscoring),
                      getDetailsName(std::get<Name>(f.t).symbol), fmt::ptr(std::get<Name>(f.t).symbol));

  handleFuncSubStmt(f);

  handleDummyArgs(std::get<std::list<Name>>(f.t), [](const Name& name) { return name.symbol; });
}

void ParseTreeVisitor::Post(const EndFunctionStmt&) {
  const Symbol* currentProcedureSymbol = currentProcedures.back().symbol;
  MCGLogger::logDebug("End function: {} ({}) ({})", mangleSymbol(currentProcedureSymbol, underscoring),
                      getDetailsName(currentProcedureSymbol), fmt::ptr(currentProcedureSymbol));

  handleEndFuncSubStmt();
}

void ParseTreeVisitor::Post(const SubroutineStmt& s) {
  MCGLogger::logDebug("\nIn subroutine: {} ({}) ({})", mangleSymbol(std::get<Name>(s.t).symbol, underscoring),
                      getDetailsName(std::get<Name>(s.t).symbol), fmt::ptr(std::get<Name>(s.t).symbol));

  handleFuncSubStmt(s);

  handleDummyArgs(std::get<std::list<DummyArg>>(s.t), [](const DummyArg& name) {
    if (const Name* n = std::get_if<Name>(&name.u)) {
      return n->symbol;
    }
    return static_cast<Symbol*>(nullptr);
  });
}

void ParseTreeVisitor::Post(const EndSubroutineStmt&) {
  const Symbol* currentProcedureSymbol = currentProcedures.back().symbol;
  MCGLogger::logDebug("End subroutine: {} ({}) ({})", mangleSymbol(currentProcedureSymbol, underscoring),
                      getDetailsName(currentProcedureSymbol), fmt::ptr(currentProcedureSymbol));

  handleEndFuncSubStmt();
}

void ParseTreeVisitor::Post(const ProcedureDesignator& p) {
  if (currentProcedures.empty())
    return;

  const Symbol* currentProcedureSymbol = currentProcedures.back().symbol;

  // if just the name is called. (as subroutine with call or as function without call)
  if (const Name* name = std::get_if<Name>(&p.u)) {
    if (!name->symbol)
      return;

    // ignore intrinsic functions
    if (!includeInstrinsics && name->symbol->attrs().test(Attr::INTRINSIC)) {
      return;
    }

    edgeM->addEdge(currentProcedureSymbol, name->symbol);

    // if called from a object with %. (base % component)
  } else if (const ProcComponentRef* procCompRef = std::get_if<ProcComponentRef>(&p.u)) {
#if LLVM_VERSION_MAJOR >= 23
    const Symbol* symbolComp = procCompRef->v.thing.Component().symbol;
#else
    const Symbol* symbolComp = procCompRef->v.thing.component.symbol;
#endif
    if (!symbolComp)
      return;

    edgeM->addEdge(currentProcedureSymbol, symbolComp);
#if LLVM_VERSION_MAJOR >= 23
    const Name* baseNameptr = std::get_if<Name>(&procCompRef->v.thing.Base().u);
#else
    const Name* baseNameptr = std::get_if<Name>(&procCompRef->v.thing.base.u);
#endif
    if (!baseNameptr)
      return;
    const Name baseName = *baseNameptr;
    if (!baseName.symbol)
      return;
    const Symbol* symbolBase = baseName.symbol;

    // handle derived types edges

    const Symbol* root = getRootTypeOfSymbol(symbolBase);
    if (!root)
      return;

    auto it = procedureOverwrites.find({root, symbolComp->name().ToString()});
    if (it == procedureOverwrites.end())
      return;
    for (const Symbol* p : it->second)
      edgeM->addEdge(currentProcedureSymbol, p);
  }
}

void ParseTreeVisitor::Post(const AssignmentStmt& a) {
  const Variable* var = &std::get<Variable>(a.t);

  const Name* name = getNameFromClassWithDesignator(*var);
  if (!name || !name->symbol)
    return;

  if (currentProcedures.empty())
    return;

  varTracking->handleTrackedVarAssignment(currentProcedures.back().symbol, name->symbol->name());
}

void ParseTreeVisitor::Post(const AllocateStmt& a) {
  const std::list<Allocation>* allocs = &std::get<std::list<Allocation>>(a.t);

  if (currentProcedures.empty())
    return;

  for (const Allocation& alloc : *allocs) {
    const AllocateObject* allocObj = &std::get<AllocateObject>(alloc.t);
    const Name* name = std::get_if<Name>(&allocObj->u);
    if (!name || !name->symbol) {
      continue;
    }

    varTracking->handleTrackedVarAssignment(currentProcedures.back().symbol, name->symbol->name());
  }
}

void ParseTreeVisitor::Post(const Call& c) {
  // not in a function. Necessary for the null() statement.
  if (currentProcedures.empty())
    return;

  const ProcedureDesignator* designator = &std::get<ProcedureDesignator>(c.t);
  const std::list<ActualArgSpec>* args = &std::get<std::list<ActualArgSpec>>(c.t);
  const Symbol* currentProcedureSymbol = currentProcedures.back().symbol;

  const Name* procName = std::get_if<Name>(&designator->u);
  if (!procName || !procName->symbol)
    return;

  std::size_t argPos = 0;
  for (const ActualArgSpec& arg : *args) {
    const ActualArg* actualArg = &std::get<ActualArg>(arg.t);
    const Indirection<Expr>* expr = std::get_if<Indirection<Expr>>(&actualArg->u);
    if (!expr)
      continue;
    const Name* name = getNameFromClassWithDesignator(expr->value());
    if (!name || !name->symbol)
      continue;

    // handle move_alloc intrinsic for allocatable vars
    if (procName->symbol->attrs().test(Attr::INTRINSIC) && procName->symbol->name() == "move_alloc") {
      varTracking->handleTrackedVarAssignment(currentProcedureSymbol, name->symbol->name());
    } else {
      // handle finalizers for allocatable vars.
      // This collects info from variables that are parse as arguments to procedures. Procedures are defined below the
      // execution part, so this need to be handled at the end of the parse tree traversal.
      TrackedVar* trackedVar = varTracking->getTrackedVarFromSourceName(currentProcedureSymbol, name->symbol->name());
      if (!trackedVar)
        continue;

      MCGLogger::logDebug("Add potential finalizers for var: {} ({}) ({})", name->symbol->name(),
                          getDetailsName(name->symbol), fmt::ptr(name->symbol));
      std::vector<const Symbol*> potInitSites;
      if (const auto* gen = procName->symbol->detailsIf<Fortran::semantics::GenericDetails>()) {
        for (const auto& specificProc : gen->specificProcs()) {
          potInitSites.emplace_back(&specificProc.get());
        }
      } else {
        potInitSites.emplace_back(procName->symbol);
      }
      PotentialFinalizer& pf = potentialFinalizers.emplace_back(argPos, potInitSites, name->symbol);
      const Symbol* root = getRootTypeOfSymbol(name->symbol);
      if (!root)
        continue;

      auto it = finalizers.find(root);
      if (it == finalizers.end())
        continue;
      for (const Symbol* f : it->second) {
        pf.addFinalizerEdge({currentProcedureSymbol, f});
        MCGLogger::logDebug("  Potential finalizer edge: {} ({}) -> {} ({})",
                            mangleSymbol(currentProcedureSymbol, underscoring), getDetailsName(currentProcedureSymbol),
                            mangleSymbol(canonicalizeSymbol(f).symbol, underscoring), getDetailsName(f));
      }
    }
  }
}

void ParseTreeVisitor::Post(const TypeDeclarationStmt& t) {
  // type declaration can be outside of procedures.
  if (currentProcedures.empty()) {
    return;
  }

  for (const EntityDecl& entity : std::get<std::list<EntityDecl>>(t.t)) {
    const Name& name = std::get<ObjectName>(entity.t);
    if (!name.symbol)
      continue;

    // skip if name is an argument to a function or subroutine
    bool isProcedureArg = false;
    std::vector<Procedure::DummyArg>& currentDummyArgs = currentProcedures.back().dummyArgs;
    if (!currentDummyArgs.empty()) {
      auto it = std::find_if(currentDummyArgs.begin(), currentDummyArgs.end(),
                             [&name](const Procedure::DummyArg& dummyArg) { return dummyArg.symbol == name.symbol; });

      if (it != currentDummyArgs.end())
        isProcedureArg = true;
    }

    bool holds_allocatable = false;
    const IntentSpec* holds_intent = nullptr;
    bool holds_save = false;
    for (const AttrSpec& attr : std::get<std::list<AttrSpec>>(t.t)) {
      if (std::holds_alternative<Allocatable>(attr.u))
        holds_allocatable = true;
      else if (std::holds_alternative<IntentSpec>(attr.u))
        holds_intent = &std::get<IntentSpec>(attr.u);
      else if (std::holds_alternative<Save>(attr.u))
        holds_save = true;
    }

    // vars with save attr are not destructed
    if (holds_save) {
      continue;
    }

    const Symbol* currentProcedureSymbol = currentProcedures.back().symbol;

    if (isProcedureArg) {
      if (!holds_allocatable) {
        if (!holds_intent) {
          // no intent attr, if not set does not call finalizer.
          MCGLogger::logDebug("Add tracking for procedure argument: {} ({}) ({})", name.symbol->name(),
                              getDetailsName(name.symbol), fmt::ptr(name.symbol));
          varTracking->addTrackedVar({name.symbol, currentProcedureSymbol, false, true});
        } else {
          if (holds_intent->v == IntentSpec::Intent::Out) {
            // intent out, calls finalizer because (7.5.6.3 line 21 and onwards)
            edgeM->addEdgesForFinalizers(types, finalizers, currentProcedureSymbol, name.symbol);
          } else if (holds_intent->v == IntentSpec::Intent::InOut) {
            // intent inout, calls finalizer when set.
            MCGLogger::logDebug("Add tracking for inout argument: {} ({}) ({})", name.symbol->name(),
                                getDetailsName(name.symbol), fmt::ptr(name.symbol));
            varTracking->addTrackedVar({name.symbol, currentProcedureSymbol, false, true});
          }
        }
      }
    } else {
      if (holds_allocatable) {
        MCGLogger::logDebug("Add tracking for allocatable variable: {} ({}) ({})", name.symbol->name(),
                            getDetailsName(name.symbol), fmt::ptr(name.symbol));
        varTracking->addTrackedVar({name.symbol, currentProcedureSymbol, false, true});
        // skip var with allocatable attr.
        // Add to trackedVars because it needs to be assigned at least once before calling a finalizers make sense.
      } else {
        edgeM->addEdgesForFinalizers(types, finalizers, currentProcedureSymbol, name.symbol);
      }
    }
  }
}

bool ParseTreeVisitor::Pre(const DerivedTypeDef&) {
  inDerivedTypeDef = true;

  // initialize with empty `Type`
  types.emplace_back();

  return true;
}

void ParseTreeVisitor::Post(const DerivedTypeDef&) {
  inDerivedTypeDef = false;

  // finalizers (must be after extends discovery)
  Type& currentType = types.back();
  const Symbol* canon = canonicalizeSymbol(currentType.typeSymbol, CanonicalMode::ByType).symbol;
  if (const DerivedTypeDetails* details = canon->detailsIf<DerivedTypeDetails>()) {
    for (const auto& final : details->finals()) {
      finalizers[getRootTypeOfSymbol(currentType.typeSymbol)].emplace_back(&final.second.get());
    }
  }

  MCGLogger::logDebug("End derived type: {} ({}) ({})", types.back().typeSymbol->name(),
                      getDetailsName(types.back().typeSymbol), fmt::ptr(types.back().typeSymbol));
}

bool ParseTreeVisitor::Pre(const DerivedTypeStmt& t) {
  if (!inDerivedTypeDef)
    return true;

  Type& currentType = types.back();
  const Name& name = std::get<Name>(t.t);
  currentType.typeSymbol = name.symbol;

  MCGLogger::logDebug("\nIn derived type: {} ({}) ({})", currentType.typeSymbol->name(),
                      getDetailsName(currentType.typeSymbol), fmt::ptr(currentType.typeSymbol));

  return true;
}

void ParseTreeVisitor::Post(const TypeBoundProcedureStmt& s) {
  if (!inDerivedTypeDef)
    return;

  // basically normal type-bound procedure statement
  if (const TypeBoundProcedureStmt::WithoutInterface* withoutInterface =
          std::get_if<TypeBoundProcedureStmt::WithoutInterface>(&s.u)) {
#if LLVM_VERSION_MAJOR >= 23
    const auto& declarations = std::get<1>(withoutInterface->t);
#else
    const auto& declarations = withoutInterface->declarations;
#endif
    for (const TypeBoundProcDecl& d : declarations) {
      const Name& name = std::get<Name>(d.t);
      if (!name.symbol)
        continue;

      Type& currentType = types.back();

      const std::optional<Name>& opt = std::get<std::optional<Name>>(d.t);
      const Symbol* value = opt ? opt->symbol : name.symbol;

      procedureOverwrites[{getRootTypeOfSymbol(currentType.typeSymbol), name.symbol->name().ToString()}].emplace_back(
          value);

      MCGLogger::logDebug("Add procedure: {} ({}) ({}) -> {} ({}) ({})", name.symbol->name(),
                          getDetailsName(name.symbol), fmt::ptr(name.symbol), value->name(), getDetailsName(value),
                          fmt::ptr(value));
    }

    // For abstract types. This is eqivalent to an abstract class in C++. In Fortran, you provide the signature of a
    // procedure for an abstract type in an extra interface block. And Flang wraps such definitions in a `WithInterface`
    // struct.
  } else if (const TypeBoundProcedureStmt::WithInterface* withInterface =
                 std::get_if<TypeBoundProcedureStmt::WithInterface>(&s.u)) {
#if LLVM_VERSION_MAJOR >= 23
    const auto& bindingNames = std::get<2>(withInterface->t);
#else
    const auto& bindingNames = withInterface->bindingNames;
#endif
    for (const Name& n : bindingNames) {
      if (!n.symbol)
        continue;

      if (const ProcBindingDetails* bindingDetails = n.symbol->detailsIf<ProcBindingDetails>()) {
        Type& currentType = types.back();

        procedureOverwrites[{getRootTypeOfSymbol(currentType.typeSymbol), n.symbol->name().ToString()}].emplace_back(
            &bindingDetails->symbol());

        MCGLogger::logDebug("Add procedure: {} ({}) ({}) -> {} ({}) ({})", n.symbol->name(), fmt::ptr(n.symbol),
                            getDetailsName(n.symbol), n.symbol->name(), getDetailsName(n.symbol), fmt::ptr(n.symbol));
      }
    }
  }
}

void ParseTreeVisitor::Post(const TypeBoundGenericStmt& s) {
  if (!inDerivedTypeDef)
    return;

  Type& currentType = types.back();

  // type-bound operators are defined as type-bound generic statements. Here we unpack them and add them
  // to the current type.
  const Indirection<GenericSpec>& genericSpec = std::get<Indirection<GenericSpec>>(s.t);
  if (const DefinedOperator* definedOperator = std::get_if<DefinedOperator>(&genericSpec.value().u)) {
    for (const Name n : std::get<std::list<Name>>(s.t)) {
      typeOperators[{getRootTypeOfSymbol(currentType.typeSymbol),
                     getOperatorStringFromDefinedOperator(definedOperator)}]
          .emplace_back(n.symbol->name().ToString());
    }
  }
}

bool ParseTreeVisitor::Pre(const InterfaceStmt&) {
  inInterfaceStmt = true;
  return true;
}

bool ParseTreeVisitor::Pre(const EndInterfaceStmt&) {
  inInterfaceStmt = false;
  inInterfaceStmtDefinedOperator = false;
  return true;
}

void ParseTreeVisitor::Post(const DefinedOperator& op) {
  if (!inInterfaceStmt)
    return;

  inInterfaceStmtDefinedOperator = true;

  // intrinsic operators with a predefined name, like +, *, etc.
  if (std::holds_alternative<DefinedOperator::IntrinsicOperator>(op.u)) {
    DefinedOperator::IntrinsicOperator intrinsicOp = std::get<DefinedOperator::IntrinsicOperator>(op.u);
    interfaceOperators.emplace_back(intrinsicOp, std::vector<const Symbol*>());
    // custom operators with a name
  } else if (std::holds_alternative<DefinedOpName>(op.u)) {
    const DefinedOpName& opName = std::get<DefinedOpName>(op.u);
    if (!opName.v.symbol)
      return;

    interfaceOperators.emplace_back(opName.v.symbol, std::vector<const Symbol*>());
  }
}

void ParseTreeVisitor::Post(const ProcedureStmt& p) {
  if (!inInterfaceStmtDefinedOperator)
    return;

  const std::list<Name>& name = std::get<std::list<Name>>(p.t);
  for (const Name& n : name) {
    if (!n.symbol)
      continue;

    if (interfaceOperators.empty()) {
      MCGLogger::logError("This should not happen. Likely there is a bug with parsing DefinedOperator's");
      continue;
    }

    interfaceOperators.back().second.push_back(n.symbol);
  }
}

bool ParseTreeVisitor::Pre(const Expr& e) {
  const Name* name = getNameFromClassWithDesignator(e);
  // true if not in a designator expr
  if (!name || !name->symbol || exprStmtWithOps.empty()) {
    if (isOperator(&e)) {
      exprStmtWithOps.emplace_back(&e);
    }

    return true;
  }

  // not in a function. So no overloaded operator is called.
  if (currentProcedures.empty())
    return true;

  for (const Expr* e : exprStmtWithOps) {
    // search in interfaceOperators first before search in derived types
    auto interfaceOp = std::find_if(interfaceOperators.begin(), interfaceOperators.end(), [&](const auto& op) {
      if (std::holds_alternative<DefinedOperator::IntrinsicOperator>(op.first)) {
        DefinedOperator::IntrinsicOperator intrinsicOp = std::get<DefinedOperator::IntrinsicOperator>(op.first);
        return compareExprIntrinsicOperator(e, intrinsicOp);
      } else if (std::holds_alternative<const Symbol*>(op.first)) {
        const Symbol* definedOpNameSym = std::get<const Symbol*>(op.first);
        if (const Expr::DefinedUnary* definedUnary = std::get_if<Expr::DefinedUnary>(&e->u)) {
          const DefinedOpName& exprOpName = std::get<0>(definedUnary->t);
          return definedOpNameSym->name() == exprOpName.v.symbol->name();
        } else if (const Expr::DefinedBinary* definedBinary = std::get_if<Expr::DefinedBinary>(&e->u)) {
          const DefinedOpName& exprOpName = std::get<0>(definedBinary->t);
          return definedOpNameSym->name() == exprOpName.v.symbol->name();
        }
      }
      return false;
    });
    if (interfaceOp != interfaceOperators.end()) {
      bool isUnaryOp = isUnaryOperator(e);
      bool isBinaryOp = isBinaryOperator(e);

      for (const Symbol* sym : interfaceOp->second) {
        const Symbol* currentProcedureSymbol = currentProcedures.back().symbol;

        // skip self calls
        if (mangleSymbol(sym, underscoring) == mangleSymbol(currentProcedureSymbol, underscoring))
          continue;

        // if unary, add potential unary operators. Same for binary operators.
        auto procedureIt =
            std::find_if(procedures.begin(), procedures.end(), [&](const Procedure& f) { return f.symbol == sym; });
        if (procedureIt != procedures.end()) {
          if ((!isUnaryOp || procedureIt->dummyArgs.size() != 1) &&
              (!isBinaryOp || procedureIt->dummyArgs.size() != 2)) {
            continue;
          }
        }

        edgeM->addEdge(currentProcedureSymbol, sym);
      }
    }

    // search in derived types. Handle polymorphic calls by adding edges for all derived types that have a procedure for
    // the operator.

    const Symbol* root = getRootTypeOfSymbol(name->symbol);
    if (!root)
      continue;

    auto op = typeOperators.find({root, getOperatorStringFromExpr(e)});
    if (op == typeOperators.end())
      continue;

    for (const std::string& opBindingName : op->second) {
      // skip self calls
      if (opBindingName == currentProcedures.back().symbol->name().ToString()) {
        continue;
      }

      auto procOverwriteIt = procedureOverwrites.find({root, opBindingName});
      if (procOverwriteIt == procedureOverwrites.end())
        continue;

      // skip self call
      bool isSelfCall = false;
      for (const Symbol* overwriteSym : procOverwriteIt->second) {
        if (overwriteSym->name() == currentProcedures.back().symbol->name()) {
          isSelfCall = true;
          break;
        }
      }
      if (isSelfCall)
        continue;

      for (const Symbol* overwriteSym : procOverwriteIt->second) {
        edgeM->addEdge(currentProcedures.back().symbol, overwriteSym);
      }
    }
  }

  return true;
}

void ParseTreeVisitor::Post(const Expr& e) {
  if (!isOperator(&e)) {
    return;
  }

  if (!exprStmtWithOps.empty()) {
    exprStmtWithOps.pop_back();
  }
}

// UseDetails may not be pointing to a module symbol, but to a symbol in the module. So we need to traverse the scope
// tree to find the module symbol.
const Symbol* GetUsedModule(const UseDetails* use) {
  const Symbol* symbol = &use->symbol();

  const Scope* scope = symbol->scope();

  while (scope) {
    if (scope->IsModule()) {
      return scope->symbol();
    }

    scope = &scope->parent();
  }

  return nullptr;
}

std::unordered_set<const Symbol*> visitedModules;

void ParseTreeVisitor::ProcessModule(const Symbol* moduleSymbol) {
  if (!moduleSymbol)
    return;

  if (!visitedModules.insert(moduleSymbol).second)
    return;

  MCGLogger::logDebug("Processing module: {}", moduleSymbol->name());

  const Scope* modScope = moduleSymbol->scope();
  if (!modScope)
    return;

  for (const auto& pair : *modScope) {
    const Symbol* symbol = &*pair.second;
    // extract derived types from module and populate types var
    if (const DerivedTypeDetails* details = symbol->detailsIf<DerivedTypeDetails>()) {
      MCGLogger::logDebug("Found derived type in module: {} ({}) ({})", symbol->name(), getDetailsName(symbol),
                          fmt::ptr(symbol));

      Type& currentType = types.emplace_back();
      currentType.typeSymbol = symbol;

      // finalizers (must be after extends discovery)
      const Symbol* canon = canonicalizeSymbol(symbol).symbol;
      if (const DerivedTypeDetails* details = canon->detailsIf<DerivedTypeDetails>()) {
        for (const auto& final : details->finals()) {
          finalizers[getRootTypeOfSymbol(currentType.typeSymbol)].emplace_back(&final.second.get());
        }
      }

      for (auto pair : *symbol->scope()) {
        const Symbol* component = &*pair.second;

        // type-bound procedures
        if (const ProcBindingDetails* procDetails = component->detailsIf<ProcBindingDetails>()) {
          procedureOverwrites[{getRootTypeOfSymbol(currentType.typeSymbol), component->name().ToString()}].emplace_back(
              &procDetails->symbol());

          MCGLogger::logDebug("Found procedure in module derived type: {} ({}) ({})", component->name(),
                              getDetailsName(component), fmt::ptr(&component));
        }

        // type-bound generic operators
        if (const GenericDetails* gen = component->detailsIf<GenericDetails>()) {
          for (const auto& p : gen->specificProcs()) {
            typeOperators[{getRootTypeOfSymbol(currentType.typeSymbol),
                           getOperatorStringFromGenericDetails(component, gen->kind())}]
                .emplace_back(p.get().name().ToString());
          }
        }
      }
    }

    // same but with interface operators
    if (const GenericDetails* gen = symbol->detailsIf<GenericDetails>()) {
      std::variant<const Symbol*, DefinedOperator::IntrinsicOperator> interfaceOp;
      std::vector<const Symbol*> procs;

      if (gen->kind().IsIntrinsicOperator()) {
        interfaceOp = variantGetIntrinsicOperator(gen->kind());
        MCGLogger::logDebug("Found interface operator in module: {}",
                            DefinedOperator::EnumToString(std::get<DefinedOperator::IntrinsicOperator>(interfaceOp)));
      } else if (gen->kind().IsDefinedOperator()) {
        interfaceOp = symbol;
        MCGLogger::logDebug("Found interface operator in module: {} ({})", symbol->name(), getDetailsName(symbol));
      } else {
        continue;
      }

      for (const auto& p : gen->specificProcs()) {
        procs.push_back(&p.get());
        MCGLogger::logDebug("  with procedure: {} ({}) ({})", p.get().name(), getDetailsName(&p.get()),
                            fmt::ptr(&p.get()));
      }

      interfaceOperators.push_back({interfaceOp, procs});
    }

    // same but with procedures
    if (const SubprogramDetails* details = symbol->detailsIf<SubprogramDetails>()) {
      // function and function dummy definition in interface
      if (!details->isFunction() && !details->isInterface())
        continue;

      std::vector<Procedure::DummyArg> dummyArgs;
      for (const Symbol* arg : details->dummyArgs()) {
        dummyArgs.emplace_back(arg, false);
      }

      procedures.emplace_back(symbol, dummyArgs);
      MCGLogger::logDebug("Found procedure in module: {} ({}) ({})", symbol->name(), getDetailsName(symbol),
                          fmt::ptr(symbol));
    }
  }

  for (const auto& pair : *modScope) {
    const Symbol* symbol = &*pair.second;

    if (const UseDetails* use = symbol->detailsIf<UseDetails>()) {
      if (const Symbol* module = GetUsedModule(use)) {
        ProcessModule(module);
      }
    }
  }
}

void ParseTreeVisitor::Post(const UseStmt& u) {
  const Symbol* useSymbol = u.moduleName.symbol;

  MCGLogger::logDebug("\nUse module: {} ({}) ({})", useSymbol->name(), getDetailsName(useSymbol), fmt::ptr(useSymbol));

  ProcessModule(useSymbol);

  MCGLogger::logDebug("Finished Use module: {} ({}) ({})", useSymbol->name(), getDetailsName(useSymbol),
                      fmt::ptr(useSymbol));
}

bool ParseTreeVisitor::Pre(const StmtFunctionStmt& s) {
  MCGLogger::logDebug("\nIn statement function: {} ({}) ({})", mangleSymbol(std::get<Name>(s.t).symbol, underscoring),
                      getDetailsName(std::get<Name>(s.t).symbol), fmt::ptr(std::get<Name>(s.t).symbol));

  handleFuncSubStmt(s);

  // hasBody flag and origin (the origin of a function is its definition)
  CgNode* node = cg->getFirstNode(mangleSymbol(currentProcedures.back().symbol, underscoring));
  if (!node) {
    return true;
  }
  node->setHasBody(true);
  node->setOrigin(currentFileName);

  return true;
}

void ParseTreeVisitor::Post(const StmtFunctionStmt& s) {
  const Symbol* currentProcedureSymbol = currentProcedures.back().symbol;
  MCGLogger::logDebug("End statement function: {} ({}) ({})", mangleSymbol(currentProcedureSymbol, underscoring),
                      getDetailsName(currentProcedureSymbol), fmt::ptr(currentProcedureSymbol));

  handleEndFuncSubStmt();
}

}  // namespace metacg::cgfcollector

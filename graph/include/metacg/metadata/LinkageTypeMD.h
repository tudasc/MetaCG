/**
 * File: LinkageTypeMD.h
 * License: Part of the MetaCG project. Licensed under BSD 3 clause license. See LICENSE.txt file at
 * https://github.com/tudasc/metacg/LICENSE.txt
 */

#ifndef METACG_LINKAGETYPEMD_H
#define METACG_LINKAGETYPEMD_H

#include "metacg/metadata/MetaData.h"

#include <cstring>

namespace metacg {

/**
 * Whether a function is marked with the extern, static and/or inline specifier in the source code.
 * A function counts as marked if any of its declarations carries the specifier.
 * Only written specifiers are recorded: a function that is implicitly inline (e.g. a constexpr function or a member
 * function defined in its class) is not marked inline, and extern "C" does not mark a function extern.
 * Static member functions are not marked static, as the keyword does not give them internal linkage.
 *
 * Additionally records the linkage computed by the compiler: whether the function is externally visible, i.e. whether
 * a declaration in another translation unit can refer to the same function. This is false for every function with
 * internal or no linkage, also those not marked static: functions in anonymous namespaces, members of classes in
 * anonymous namespaces or of local classes, template instantiations with translation-unit-local arguments, and lambdas
 * in such contexts. It is true e.g. for lambdas in inline functions, which are the same entity in every translation
 * unit.
 *
 * Also records whether a function is marked weak (`__attribute__((weak))` or `#pragma weak`) on any of its
 * declarations. If the function is defined in the translation unit, this is whether the definition is weak, i.e. the
 * linker uses a strong definition of the same function from another translation unit instead of it.
 *
 * Serialized as {"markedExtern": <bool>, "markedStatic": <bool>, "markedInline": <bool>, "markedWeak": <bool>,
 * "externallyVisible": <bool>}. Missing fields default to false.
 * Merging keeps extern, static and inline if either side is marked with it, as every translation unit sees only its own
 * declarations.
 * Weak follows the node whose core attributes the merge keeps, as it describes the definition the linker uses: the
 * source's value if the merge replaces the target node with the source node, otherwise the own value.
 * A merged function is externally visible only if both sides are: a function that is local to a translation unit
 * stays local if it is (wrongly) merged with another one.
 */
class LinkageTypeMD : public MetaData::Registrar<LinkageTypeMD> {
 public:
  static constexpr const char* key = "linkageType";

  LinkageTypeMD() = default;

  LinkageTypeMD(bool markedExtern, bool markedStatic, bool markedInline, bool markedWeak, bool externallyVisible)
      : markedExtern(markedExtern),
        markedStatic(markedStatic),
        markedInline(markedInline),
        markedWeak(markedWeak),
        externallyVisible(externallyVisible) {}

  explicit LinkageTypeMD(const nlohmann::json& j, StrToNodeMapping&) {
    MCGLogger::logTrace("LinkageTypeMD from json");
    if (!j.is_object()) {
      MCGLogger::logErrorUnique("Could not retrieve meta data for {}", key);
      return;
    }
    markedExtern = j.value("markedExtern", false);
    markedStatic = j.value("markedStatic", false);
    markedInline = j.value("markedInline", false);
    markedWeak = j.value("markedWeak", false);
    externallyVisible = j.value("externallyVisible", false);
  }

  LinkageTypeMD(const LinkageTypeMD& other) = default;

  const char* getKey() const final { return key; }

  nlohmann::json toJson(NodeToStrMapping&) const final {
    return {{"markedExtern", markedExtern},
            {"markedStatic", markedStatic},
            {"markedInline", markedInline},
            {"markedWeak", markedWeak},
            {"externallyVisible", externallyVisible}};
  }

  void merge(const MetaData& toMerge, std::optional<MergeAction> action, const GraphMapping&) final {
    if (std::strcmp(toMerge.getKey(), getKey()) != 0) {
      MCGLogger::logError("The MetaData which was tried to merge with LinkageTypeMD was of a different MetaData type");
      abort();
    }
    const auto* toMergeDerived = static_cast<const LinkageTypeMD*>(&toMerge);
    markedExtern |= toMergeDerived->markedExtern;
    markedStatic |= toMergeDerived->markedStatic;
    markedInline |= toMergeDerived->markedInline;
    if (action && action->replace) {
      markedWeak = toMergeDerived->markedWeak;
    }
    externallyVisible &= toMergeDerived->externallyVisible;
  }

  std::unique_ptr<MetaData> clone() const final { return std::make_unique<LinkageTypeMD>(*this); }

  void applyMapping(const GraphMapping&) override {}

  bool markedExtern{false};
  bool markedStatic{false};
  bool markedInline{false};
  bool markedWeak{false};
  bool externallyVisible{false};
};

}  // namespace metacg

#endif  // METACG_LINKAGETYPEMD_H

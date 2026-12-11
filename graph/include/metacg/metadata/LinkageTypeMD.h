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
 * Serialized as {"markedExtern": <bool>, "markedStatic": <bool>, "markedInline": <bool>}.
 * Merging keeps a specifier if either side is marked with it, as every translation unit sees only its own declarations.
 */
class LinkageTypeMD : public MetaData::Registrar<LinkageTypeMD> {
 public:
  static constexpr const char* key = "linkageType";

  LinkageTypeMD() = default;

  LinkageTypeMD(bool markedExtern, bool markedStatic, bool markedInline)
      : markedExtern(markedExtern), markedStatic(markedStatic), markedInline(markedInline) {}

  explicit LinkageTypeMD(const nlohmann::json& j, StrToNodeMapping&) {
    MCGLogger::logTrace("LinkageTypeMD from json");
    if (!j.is_object()) {
      MCGLogger::logErrorUnique("Could not retrieve meta data for {}", key);
      return;
    }
    markedExtern = j.value("markedExtern", false);
    markedStatic = j.value("markedStatic", false);
    markedInline = j.value("markedInline", false);
  }

  LinkageTypeMD(const LinkageTypeMD& other) = default;

  const char* getKey() const final { return key; }

  nlohmann::json toJson(NodeToStrMapping&) const final {
    return {{"markedExtern", markedExtern}, {"markedStatic", markedStatic}, {"markedInline", markedInline}};
  }

  void merge(const MetaData& toMerge, std::optional<MergeAction>, const GraphMapping&) final {
    if (std::strcmp(toMerge.getKey(), getKey()) != 0) {
      MCGLogger::logError("The MetaData which was tried to merge with LinkageTypeMD was of a different MetaData type");
      abort();
    }
    const auto* toMergeDerived = static_cast<const LinkageTypeMD*>(&toMerge);
    markedExtern |= toMergeDerived->markedExtern;
    markedStatic |= toMergeDerived->markedStatic;
    markedInline |= toMergeDerived->markedInline;
  }

  std::unique_ptr<MetaData> clone() const final { return std::make_unique<LinkageTypeMD>(*this); }

  void applyMapping(const GraphMapping&) override {}

  bool markedExtern{false};
  bool markedStatic{false};
  bool markedInline{false};
};

}  // namespace metacg

#endif  // METACG_LINKAGETYPEMD_H

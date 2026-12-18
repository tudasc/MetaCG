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
 * This Metadata collects linkage information of a function.
 * It stores whether a function is marked with the extern, static and/or inline specifier in the source code.
 * Implicits inline and extern "C" are not stored
 * Static member functions are not marked static, as it does not affect linkage
 *
 * It also stores external visibility, as internal functions are not valid targets for the linkers resolution step
 *
 * Lastly, it stores whether the function is a weak symbol, as a linker will overwrite the function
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
    //extern, static and inline can be annotated on any declaration but spread to all declarations
    markedExtern |= toMergeDerived->markedExtern;
    markedStatic |= toMergeDerived->markedStatic;
    markedInline |= toMergeDerived->markedInline;
    if (action && action->replace) {
      markedWeak = toMergeDerived->markedWeak;
    }


    //Both should be identical, fallback to the lower visibility of the two
    //This marks the node as TU local, meaning it will not be a valid merge target for future merges anymore
    if (!externallyVisible==toMergeDerived->externallyVisible) {
      MCGLogger::logWarnUnique( "Found merge of two nodes with differing visibilities\n Consider using a stronger merge policy");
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

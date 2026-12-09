/**
 * File: DeclarationsMD.h
 * License: Part of the MetaCG project. Licensed under BSD 3 clause license. See LICENSE.txt file at
 * https://github.com/tudasc/metacg/LICENSE.txt
 */

#ifndef METACG_DECLARATIONSMD_H
#define METACG_DECLARATIONSMD_H

#include "metacg/metadata/MetaData.h"

#include <cstring>
#include <set>
#include <string>
#include <tuple>

namespace metacg {

/// A source location a function is declared at
struct DeclarationLocation {
  std::string file;
  unsigned int line{0};

  bool operator<(const DeclarationLocation& other) const {
    return std::tie(file, line) < std::tie(other.file, other.line);
  }
  bool operator==(const DeclarationLocation& other) const { return file == other.file && line == other.line; }
};

inline void to_json(nlohmann::json& j, const DeclarationLocation& loc) {
  j = nlohmann::json{{"file", loc.file}, {"line", loc.line}};
}

inline void from_json(const nlohmann::json& j, DeclarationLocation& loc) {
  j.at("file").get_to(loc.file);
  j.at("line").get_to(loc.line);
}

/**
 * The locations of all declarations of a function, including its definition.
 * Serialized as {"locations": [{"file": <path>, "line": <line>}, ...]}, sorted by file and line.
 * Merging unites the locations, so a merged graph holds the declarations seen in all translation units.
 */
class DeclarationsMD : public MetaData::Registrar<DeclarationsMD> {
 public:
  static constexpr const char* key = "declarations";

  DeclarationsMD() = default;

  explicit DeclarationsMD(const nlohmann::json& j, StrToNodeMapping&) {
    MCGLogger::logTrace("DeclarationsMD from json");
    if (j.is_null()) {
      MCGLogger::logErrorUnique("Could not retrieve meta data for {}", key);
      return;
    }
    auto it = j.find("locations");
    if (it == j.end() || !it->is_array()) {
      MCGLogger::logErrorUnique("Found {} metadata without a locations array", key);
      return;
    }
    locations = it->get<std::set<DeclarationLocation>>();
  }

  DeclarationsMD(const DeclarationsMD& other) : locations(other.locations) {}

  const char* getKey() const final { return key; }

  nlohmann::json toJson(NodeToStrMapping&) const final { return {{"locations", locations}}; }

  void merge(const MetaData& toMerge, std::optional<MergeAction>, const GraphMapping&) final {
    if (std::strcmp(toMerge.getKey(), getKey()) != 0) {
      MCGLogger::logError("The MetaData which was tried to merge with DeclarationsMD was of a different MetaData type");
      abort();
    }
    // Every translation unit sees its own subset of the declarations, keep all of them
    const auto* toMergeDerived = static_cast<const DeclarationsMD*>(&toMerge);
    locations.insert(toMergeDerived->locations.begin(), toMergeDerived->locations.end());
  }

  std::unique_ptr<MetaData> clone() const final { return std::make_unique<DeclarationsMD>(*this); }

  void applyMapping(const GraphMapping&) override {}

  std::set<DeclarationLocation> locations;
};

}  // namespace metacg

#endif  // METACG_DECLARATIONSMD_H

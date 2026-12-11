/**
 * File: VersionTwoMCGWriter.cpp
 * License: Part of the MetaCG project. Licensed under BSD 3 clause license. See LICENSE.txt file at
 * https://github.com/tudasc/metacg/LICENSE.txt
 */

#include "metacg/io/VersionTwoMCGWriter.h"
#include "metacg/MCGManager.h"
#include "metacg/io/VersionFourMCGWriter.h"
#include "metacg/metadata/OverrideMD.h"
#include <set>

using namespace metacg;

void metacg::io::VersionTwoMCGWriter::write(const metacg::Callgraph* cg, metacg::io::JsonSink& js) {
  // Check for nodes with duplicate function names - this is not supported by V2.
  if (cg->hasDuplicateNames()) {
    MCGLogger::logError(
        "There are multiple nodes with the same node - this is not allowed in format version 2."
        "Duplicate names will be disambiguated by adding a suffix to the function name."
        "Consider exporting using version 4 instead to retain the original names. ");
    // TOOD: Should this be considered fatal?
  }

  nlohmann::json j;
  attachMCGFormatHeader(j);

  io::JsonSink v4JsonSink;
  io::VersionFourMCGWriter v4Writer;
  v4Writer.setExportSorted(this->exportSorted);
  v4Writer.setUseNamesAsIds(true);
  v4Writer.write(cg, v4JsonSink);

  auto v4Json = v4JsonSink.getJson();
  auto& jsonCG = v4Json[fileInfo.formatInfo.cgFieldName];

  downgradeV4FormatToV2Format(jsonCG, exportSorted);

  j.at(fileInfo.formatInfo.cgFieldName) = std::move(jsonCG);
  js.setJson(j);
}

void metacg::io::VersionTwoMCGWriter::downgradeV4FormatToV2Format(nlohmann::json& j, bool sortCallers) {
  // V2 does not support global metadata
  j.erase("meta");
  auto& jNodes = j["nodes"];

  // Iterate over all nodes
  for (auto& it : jNodes.items()) {
    auto& jNode = it.value();

    // Function names are already used as keys, so we don't have to change anything here.
    jNode.erase("functionName");

    // Convert callees with edge metadata into a simple callee array. Callers are identified in a second pass, when all
    // nodes are present.
    auto jCalleesV2 = nlohmann::json::array();
    auto& jCallees = jNode["callees"];
    for (auto& jCallee : jCallees.items()) {
      jCalleesV2.push_back(jCallee.key());
      // Ignoring edge metadata, as not supported in V2
    }
    jNode.erase("callees");
    jNode["callers"] = nlohmann::json::array();
    jNode["callees"] = std::move(jCalleesV2);

    auto& jMeta = jNode["meta"];

    // If fileProperties metadata is already attached, put the origin entry there.
    // Otherwise, create the metadata if the origin is not null.
    if (jMeta.contains("fileProperties")) {
      auto& jFileProps = jMeta["fileProperties"];
      const auto& jNodeOrigin = jNode["origin"];
      // FileInfoMD potentiall serializes the origin optional as null, so check the type before reading the string.
      if (jFileProps.contains("origin") && !jFileProps["origin"].is_null() && jFileProps["origin"].is_string() &&
          !jFileProps["origin"].get<std::string>().empty()) {
        // An origin already stored in the metadata (e.g. by cgcollector2) is kept.
        // Warn if it disagrees with the node origin.
        if (!jNodeOrigin.is_null() && jNodeOrigin != jFileProps["origin"]) {
          MCGLogger::logWarn(
              "Node {}: origin {} differs from origin {} in fileProperties metadata. Keeping the metadata origin.",
              it.key(), jNodeOrigin.dump(), jFileProps["origin"].dump());
        }
      } else if (!jNodeOrigin.is_null()) {
        jFileProps["origin"] = jNodeOrigin;
      } else {
        // The expected behavior in V2 is to put an empty string if the origin is null.
        jFileProps["origin"] = "";
      }
    } else if (!jNode["origin"].is_null()) {
      // V2 does not support origin as a node member.
      // Attach FileInfoMD with defaults for line and systemInclude
      // Fixme: we have no way to tell "no system include" from unkown
      jMeta["fileProperties"] = nlohmann::json::object();
      jMeta["fileProperties"]["origin"] = jNode["origin"];
      jMeta["fileProperties"]["lineNumber"] = 0;
      jMeta["fileProperties"]["systemInclude"] = false;
    }
    jNode.erase("origin");

    jNode["isVirtual"] = false;
    jNode["doesOverride"] = false;
    jNode["overrides"] = nlohmann::json::array();
    jNode["overriddenBy"] = nlohmann::json::array();
    if (jMeta.contains("overrideMD")) {
      jNode["isVirtual"] = true;
      auto& jOverrideMD = jMeta["overrideMD"];
      if (!jOverrideMD["overrides"].empty()) {
        jNode["doesOverride"] = true;
        jNode["overrides"] = jOverrideMD["overrides"];
      }
      jNode["overriddenBy"] = jOverrideMD["overriddenBy"];
      jMeta.erase("overrideMD");
    }

    // In V2, the meta field is traditionally set to null if empty
    if (jMeta.empty()) {
      jMeta = nullptr;
    }
  }

  // Iterate again to write callers
  for (auto& it : jNodes.items()) {
    auto& jNode = it.value();
    for (auto& callee : jNode["callees"]) {
      jNodes[callee]["callers"].push_back(it.key());
    }
  }

  // Finally, sort callers (if requested)
  if (sortCallers) {
    for (auto& it : jNodes.items()) {
      auto& jNode = it.value();
      std::sort(jNode["callers"].begin(), jNode["callers"].end());
    }
  }

  // Remove "nodes" layer
  j = std::move(jNodes);
}

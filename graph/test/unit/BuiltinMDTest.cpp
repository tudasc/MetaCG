/**
 * File: BuiltinMDTest.cpp
 * License: Part of the MetaCG project. Licensed under BSD 3 clause license. See LICENSE.txt file at
 * https://github.com/tudasc/metacg/LICENSE.txt
 */

#include "metacg/io/IdMapping.h"
#include "metacg/metadata/CodeStatisticsMD.h"
#include "metacg/metadata/DeclarationsMD.h"
#include "metacg/metadata/LinkageTypeMD.h"
#include "metacg/metadata/LoopMD.h"
#include "metacg/metadata/NumConditionalBranchMD.h"
#include "metacg/metadata/NumOperationsMD.h"
#include "nlohmann/json.hpp"
#include "gtest/gtest.h"

using namespace metacg;
using json = nlohmann::json;

namespace {

struct NoStrMapping : public metacg::StrToNodeMapping {
  CgNode* getNodeFromStr(const std::string&) override { return nullptr; }
};

struct NoNodeMapping : public metacg::NodeToStrMapping {
  std::string getStrFromNode(NodeId) override { return ""; }
};

// ---------------------------------------------------------------------------------------------------------------------
// Tests ported from the removed PGIS test suite (pgis/test/unit/PIRAPGISMetadataTest.cpp).
// They round-trip default-constructed metadata through toJson and the json constructor.
// ---------------------------------------------------------------------------------------------------------------------

TEST(BuiltinMDTest, CodeStatisticsMD) {
  CodeStatisticsMD origMetadata;

  NoNodeMapping nodeMapping;
  const auto j = origMetadata.toJson(nodeMapping);
  EXPECT_TRUE(j.contains("numVars"));
  EXPECT_EQ(j.at("numVars"), origMetadata.numVars);

  NoStrMapping strMapping;
  CodeStatisticsMD jsonMetadata(j, strMapping);
  EXPECT_EQ(jsonMetadata.numVars, origMetadata.numVars);
}

TEST(BuiltinMDTest, NumConditionalBranchMD) {
  NumConditionalBranchMD origMetadata;

  NoNodeMapping nodeMapping;
  const auto j = origMetadata.toJson(nodeMapping);
  EXPECT_EQ(j.at("count").get<int>(), origMetadata.numConditionalBranches);

  NoStrMapping strMapping;
  NumConditionalBranchMD jsonMetadata(j, strMapping);
  EXPECT_EQ(jsonMetadata.numConditionalBranches, origMetadata.numConditionalBranches);
}

TEST(BuiltinMDTest, NumOperationsMD) {
  NumOperationsMD origMetadata;

  NoNodeMapping nodeMapping;
  const auto j = origMetadata.toJson(nodeMapping);
  EXPECT_TRUE(j.contains("numberOfIntOps"));
  EXPECT_EQ(j.at("numberOfIntOps"), origMetadata.numberOfIntOps);
  EXPECT_TRUE(j.contains("numberOfFloatOps"));
  EXPECT_EQ(j.at("numberOfFloatOps"), origMetadata.numberOfFloatOps);
  EXPECT_TRUE(j.contains("numberOfControlFlowOps"));
  EXPECT_EQ(j.at("numberOfControlFlowOps"), origMetadata.numberOfControlFlowOps);
  EXPECT_TRUE(j.contains("numberOfMemoryAccesses"));
  EXPECT_EQ(j.at("numberOfMemoryAccesses"), origMetadata.numberOfMemoryAccesses);

  NoStrMapping strMapping;
  NumOperationsMD jsonMetadata(j, strMapping);
  EXPECT_EQ(jsonMetadata.numberOfIntOps, origMetadata.numberOfIntOps);
  EXPECT_EQ(jsonMetadata.numberOfFloatOps, origMetadata.numberOfFloatOps);
  EXPECT_EQ(jsonMetadata.numberOfControlFlowOps, origMetadata.numberOfControlFlowOps);
  EXPECT_EQ(jsonMetadata.numberOfMemoryAccesses, origMetadata.numberOfMemoryAccesses);
}

TEST(BuiltinMDTest, LoopDepthMD) {
  LoopDepthMD origMetadata;

  NoNodeMapping nodeMapping;
  const auto j = origMetadata.toJson(nodeMapping);
  EXPECT_EQ(j.at("depth").get<int>(), origMetadata.loopDepth);

  NoStrMapping strMapping;
  LoopDepthMD jsonMetadata(j, strMapping);
  EXPECT_EQ(jsonMetadata.loopDepth, origMetadata.loopDepth);
}

TEST(BuiltinMDTest, GlobalLoopDepthMD) {
  GlobalLoopDepthMD origMetadata;

  NoNodeMapping nodeMapping;
  const auto j = origMetadata.toJson(nodeMapping);
  EXPECT_EQ(j.at("depth").get<int>(), origMetadata.globalLoopDepth);

  NoStrMapping strMapping;
  GlobalLoopDepthMD jsonMetadata(j, strMapping);
  EXPECT_EQ(jsonMetadata.globalLoopDepth, origMetadata.globalLoopDepth);
}

// ---------------------------------------------------------------------------------------------------------------------
// New tests: read non-default values, in both the current object form and the legacy plain-value form.
// ---------------------------------------------------------------------------------------------------------------------

TEST(BuiltinMDTest, NumConditionalBranchMDReadsBothForms) {
  NoStrMapping strMapping;
  NoNodeMapping nodeMapping;

  NumConditionalBranchMD fromObject(json{{"count", 7}}, strMapping);
  EXPECT_EQ(fromObject.numConditionalBranches, 7);
  EXPECT_EQ(fromObject.toJson(nodeMapping), (json{{"count", 7}}));

  NumConditionalBranchMD fromLegacy(json(5), strMapping);
  EXPECT_EQ(fromLegacy.numConditionalBranches, 5);
  EXPECT_EQ(fromLegacy.toJson(nodeMapping), (json{{"count", 5}}));
}

TEST(BuiltinMDTest, LoopDepthMDReadsBothForms) {
  NoStrMapping strMapping;
  NoNodeMapping nodeMapping;

  LoopDepthMD fromObject(json{{"depth", 3}}, strMapping);
  EXPECT_EQ(fromObject.loopDepth, 3);
  EXPECT_EQ(fromObject.toJson(nodeMapping), (json{{"depth", 3}}));

  LoopDepthMD fromLegacy(json(2), strMapping);
  EXPECT_EQ(fromLegacy.loopDepth, 2);
  EXPECT_EQ(fromLegacy.toJson(nodeMapping), (json{{"depth", 2}}));
}

TEST(BuiltinMDTest, GlobalLoopDepthMDReadsBothForms) {
  NoStrMapping strMapping;
  NoNodeMapping nodeMapping;

  GlobalLoopDepthMD fromObject(json{{"depth", 4}}, strMapping);
  EXPECT_EQ(fromObject.globalLoopDepth, 4);
  EXPECT_EQ(fromObject.toJson(nodeMapping), (json{{"depth", 4}}));

  GlobalLoopDepthMD fromLegacy(json(6), strMapping);
  EXPECT_EQ(fromLegacy.globalLoopDepth, 6);
  EXPECT_EQ(fromLegacy.toJson(nodeMapping), (json{{"depth", 6}}));
}

TEST(BuiltinMDTest, CodeStatisticsMDReadsValue) {
  NoStrMapping strMapping;
  NoNodeMapping nodeMapping;

  CodeStatisticsMD md(json{{"numVars", 12}}, strMapping);
  EXPECT_EQ(md.numVars, 12);
  EXPECT_EQ(md.toJson(nodeMapping), (json{{"numVars", 12}}));
}

TEST(BuiltinMDTest, NumOperationsMDReadsValues) {
  NoStrMapping strMapping;
  NoNodeMapping nodeMapping;

  const json j{{"numberOfIntOps", 1},
               {"numberOfFloatOps", 2},
               {"numberOfControlFlowOps", 3},
               {"numberOfMemoryAccesses", 4}};
  NumOperationsMD md(j, strMapping);
  EXPECT_EQ(md.numberOfIntOps, 1);
  EXPECT_EQ(md.numberOfFloatOps, 2);
  EXPECT_EQ(md.numberOfControlFlowOps, 3);
  EXPECT_EQ(md.numberOfMemoryAccesses, 4);
  EXPECT_EQ(md.toJson(nodeMapping), j);
}

TEST(BuiltinMDTest, DeclarationsMDRoundtrip) {
  NoStrMapping strMapping;
  NoNodeMapping nodeMapping;

  // Unsorted and with a duplicate, the metadata stores a sorted set
  const json j{{"locations",
                {{{"file", "b.cpp"}, {"line", 3}},
                 {{"file", "a.h"}, {"line", 7}},
                 {{"file", "a.h"}, {"line", 2}},
                 {{"file", "b.cpp"}, {"line", 3}}}}};
  DeclarationsMD md(j, strMapping);
  ASSERT_EQ(md.locations.size(), 3);
  const json expected{
      {"locations",
       {{{"file", "a.h"}, {"line", 2}}, {{"file", "a.h"}, {"line", 7}}, {{"file", "b.cpp"}, {"line", 3}}}}};
  EXPECT_EQ(md.toJson(nodeMapping), expected);

  DeclarationsMD fromJson(md.toJson(nodeMapping), strMapping);
  EXPECT_EQ(fromJson.locations, md.locations);

  DeclarationsMD empty;
  EXPECT_EQ(empty.toJson(nodeMapping), (json{{"locations", json::array()}}));
}

TEST(BuiltinMDTest, DeclarationsMDMergeUnitesLocations) {
  DeclarationsMD a;
  a.locations = {{"a.h", 2}, {"a.cpp", 4}};
  DeclarationsMD b;
  b.locations = {{"a.h", 2}, {"b.cpp", 3}};

  a.merge(b, std::nullopt, {});
  const std::set<DeclarationLocation> expected{{"a.cpp", 4}, {"a.h", 2}, {"b.cpp", 3}};
  EXPECT_EQ(a.locations, expected);
  // The merged-in metadata is not changed
  EXPECT_EQ(b.locations.size(), 2);
}

TEST(BuiltinMDTest, LinkageTypeMDRoundtrip) {
  NoStrMapping strMapping;
  NoNodeMapping nodeMapping;

  const json j{{"markedExtern", false}, {"markedStatic", true}, {"markedInline", true}};
  LinkageTypeMD md(j, strMapping);
  EXPECT_FALSE(md.markedExtern);
  EXPECT_TRUE(md.markedStatic);
  EXPECT_TRUE(md.markedInline);
  EXPECT_EQ(md.toJson(nodeMapping), j);

  LinkageTypeMD empty;
  EXPECT_EQ(empty.toJson(nodeMapping),
            (json{{"markedExtern", false}, {"markedStatic", false}, {"markedInline", false}}));

  // Missing fields default to unmarked
  LinkageTypeMD partial(json{{"markedExtern", true}}, strMapping);
  EXPECT_TRUE(partial.markedExtern);
  EXPECT_FALSE(partial.markedStatic);
  EXPECT_FALSE(partial.markedInline);
}

TEST(BuiltinMDTest, LinkageTypeMDIsRegistered) {
  NoStrMapping strMapping;
  NoNodeMapping nodeMapping;
  const json j{{"markedExtern", true}, {"markedStatic", false}, {"markedInline", true}};
  auto md = MetaData::create<>(LinkageTypeMD::key, j, strMapping);
  ASSERT_NE(md, nullptr);
  EXPECT_EQ(md->toJson(nodeMapping), j);
}

TEST(BuiltinMDTest, LinkageTypeMDMergeKeepsMarkedSpecifiers) {
  LinkageTypeMD a(true, false, false);
  const LinkageTypeMD b(false, false, true);

  a.merge(b, std::nullopt, {});
  EXPECT_TRUE(a.markedExtern);
  EXPECT_FALSE(a.markedStatic);
  EXPECT_TRUE(a.markedInline);
  // The merged-in metadata is not changed
  EXPECT_FALSE(b.markedExtern);
}

}  // namespace

/**
 * File: CallgraphTest.cpp
 * License: Part of the MetaCG project. Licensed under BSD 3 clause license. See LICENSE.txt file at
 * https://github.com/tudasc/metacg/LICENSE.txt
 */

#include "metacg/Callgraph.h"
#include "metacg/CgNode.h"
#include "metacg/metadata/MetaData.h"
#include "metacg/metadata/OverrideMD.h"
#include "gtest/gtest.h"

namespace {
TEST(Callgraph, EmpytCG) {
  metacg::Callgraph cg;

  EXPECT_EQ(cg.getMain(), nullptr);
  EXPECT_EQ(cg.hasNode("foo"), false);
  EXPECT_EQ(cg.hasDuplicateNames(), false);
  EXPECT_EQ(cg.getFirstNode("foo"), nullptr);
  EXPECT_EQ(cg.size(), 0);
  EXPECT_EQ(cg.getNodeCount(), 0);

  // Query some random "node ID"
  {
    auto callees = cg.getCallees(0);
    EXPECT_EQ(callees.size(), 0);
  }
  {
    auto callers = cg.getCallers(0);
    EXPECT_EQ(callers.size(), 0);
  }
}

TEST(Callgraph, getOrInsertOneNodeNotMain) {
  metacg::Callgraph cg;

  EXPECT_EQ(cg.size(), 0);
  EXPECT_EQ(cg.getNodeCount(), 0);

  std::string n1Name("n1");
  cg.getOrInsertNode(n1Name);

  EXPECT_EQ(cg.size(), 1);
  EXPECT_EQ(cg.getNodeCount(), 1);

  // We did not insert a main node
  EXPECT_EQ(cg.getMain(), nullptr);

  auto n1Node = cg.getFirstNode(n1Name);
  EXPECT_EQ(n1Node->getFunctionName(), n1Name);
}

TEST(Callgraph, getOrInsertMultiIdentNoOrigin) {
  metacg::Callgraph cg;

  std::string n1Name("foo");
  cg.getOrInsertNode(n1Name);
  // This does not insert a new node and does not change the existing one
  cg.getOrInsertNode(n1Name, {}, true);
  cg.getOrInsertNode(n1Name, {}, true, true);
  EXPECT_EQ(cg.getNodeCount(), 1);

  auto n1Node = cg.getFirstNode(n1Name);
  EXPECT_EQ(n1Node->has<metacg::OverrideMD>(), false);
}

TEST(Callgraph, getOrInsertMultiIdentDiffOrigin) {
  metacg::Callgraph cg;

  std::string n1Name("foo");
  std::string n1OrigA("Orig::A");
  std::string n1OrigB("Orig::B");
  cg.getOrInsertNode(n1Name, n1OrigA);
  // getOrInsertNode returns the first node if already exists with that name
  cg.getOrInsertNode(n1Name, n1OrigB, true);
  cg.getOrInsertNode(n1Name, n1OrigB, true, true);
  EXPECT_EQ(cg.getNodeCount(), 1);

  // getOrInsertNode returned an existing node
  EXPECT_FALSE(cg.hasDuplicateNames());

  auto n1Node = cg.getFirstNode(n1Name);
  EXPECT_EQ(n1Node->has<metacg::OverrideMD>(), false);
  EXPECT_EQ(cg.getMain(), nullptr);
}

TEST(Callgraph, insertGetOrInsertMultiIdentNoOrigin) {
  metacg::Callgraph cg;

  std::string n1Name("foo");
  cg.insert(n1Name);
  // This does not insert a new node and does not change the existing one
  cg.getOrInsertNode(n1Name, {}, true);
  cg.getOrInsertNode(n1Name, {}, true, true);
  EXPECT_EQ(cg.getNodeCount(), 1);

  // getOrInsertNode returned an existing node
  EXPECT_FALSE(cg.hasDuplicateNames());

  auto n1Node = cg.getFirstNode(n1Name);
  EXPECT_EQ(n1Node->has<metacg::OverrideMD>(), false);
  EXPECT_EQ(cg.getMain(), nullptr);
}

TEST(Callgraph, insertGetOrInsertMultiIdentDiffOrigin) {
  metacg::Callgraph cg;

  std::string n1Name("foo");
  std::string n1OrigA("Orig::A");
  std::string n1OrigB("Orig::B");
  // insert always inserts a new node
  cg.insert(n1Name, n1OrigA);
  cg.insert(n1Name, n1OrigA, true);
  // getOrInsertNode returns the first node if already exists with that name
  cg.getOrInsertNode(n1Name, n1OrigB, true, true);
  EXPECT_EQ(cg.getNodeCount(), 2);

  // insert does add a new node with the same name
  EXPECT_TRUE(cg.hasDuplicateNames());

  auto n1Node = cg.getFirstNode(n1Name);
  EXPECT_EQ(n1Node->has<metacg::OverrideMD>(), false);
  EXPECT_EQ(cg.getMain(), nullptr);
}

TEST(Callgraph, insertMultiIdentDiffOrigin) {
  metacg::Callgraph cg;

  std::string n1Name("foo");
  std::string n1OrigA("Orig::A");
  std::string n1OrigB("Orig::B");
  // insert always inserts a new node
  cg.insert(n1Name, n1OrigA);
  cg.insert(n1Name, n1OrigB);
  EXPECT_EQ(cg.getNodeCount(), 2);
  EXPECT_EQ(cg.countNodes(n1Name), 2);

  // insert does add a new node with the same name
  EXPECT_TRUE(cg.hasDuplicateNames());

  auto n1Node = cg.getFirstNode(n1Name);
  EXPECT_EQ(n1Node->getOrigin(), n1OrigA);
}

TEST(Callgraph, singleEdge) {
  metacg::Callgraph cg;

  std::string n1Name("foo");
  std::string n1OrigA("Orig::A");
  cg.insert(n1Name);

  // No edge exists by default
  EXPECT_FALSE(cg.existsEdge(*cg.getSingleNode(n1Name), *cg.getSingleNode(n1Name)));

  // Insert single edge (by Node&)
  EXPECT_TRUE(cg.addEdge(*cg.getSingleNode(n1Name), *cg.getSingleNode(n1Name)));
  EXPECT_TRUE(cg.existsEdge(*cg.getSingleNode(n1Name), *cg.getSingleNode(n1Name)));
  EXPECT_FALSE(cg.addEdge(*cg.getSingleNode(n1Name), *cg.getSingleNode(n1Name)));

  // Remove single edge (by Node&)
  EXPECT_TRUE(cg.removeEdge(*cg.getSingleNode(n1Name), *cg.getSingleNode(n1Name)));
  EXPECT_FALSE(cg.existsEdge(*cg.getSingleNode(n1Name), *cg.getSingleNode(n1Name)));
  EXPECT_FALSE(cg.removeEdge(*cg.getSingleNode(n1Name), *cg.getSingleNode(n1Name)));

  // Insert single edge (by name)
  EXPECT_TRUE(cg.addEdge(n1Name, n1Name));
  EXPECT_TRUE(cg.existsEdge(*cg.getSingleNode(n1Name), *cg.getSingleNode(n1Name)));
  EXPECT_FALSE(cg.addEdge(n1Name, n1Name));

  // Remove single edge (by name)
  EXPECT_TRUE(cg.removeEdge(n1Name, n1Name));
  EXPECT_FALSE(cg.existsEdge(*cg.getSingleNode(n1Name), *cg.getSingleNode(n1Name)));
  EXPECT_FALSE(cg.removeEdge(n1Name, n1Name));
}

TEST(Callgraph, singleEdgeMultiNode) {
  metacg::Callgraph cg;

  std::string n1Name("foo");
  std::string n1OrigA("Orig::A");
  std::string n1OrigB("Orig::B");
  // insert always inserts a new node
  auto& n1a = cg.insert(n1Name, n1OrigA);
  auto& n1b = cg.insert(n1Name, n1OrigB);

  // Graph holds two nodes with the same name, no insertion
  EXPECT_FALSE(cg.addEdge(n1Name, n1Name));

  auto nodes = cg.getAllNodesWithName(n1Name);
  // For individual nodes with name n1Name, add an edge, and remove it again
  // to see if the behavior matches
  for (const auto n : nodes) {
    EXPECT_TRUE(cg.addEdge(n, n));
    EXPECT_FALSE(cg.addEdge(n, n));

    EXPECT_TRUE(cg.existsEdge(n, n));

    EXPECT_TRUE(cg.removeEdge(n, n));
    EXPECT_FALSE(cg.removeEdge(n, n));

    EXPECT_FALSE(cg.existsEdge(n, n));
  }

  EXPECT_TRUE(cg.addEdge(n1a, n1a));
  EXPECT_FALSE(cg.addEdge(n1a, n1a));
  EXPECT_TRUE(cg.existsAnyEdge(n1Name, n1Name));
  {
    // Only that particular edge exists.
    auto callees = cg.getCallees(n1a);
    EXPECT_EQ(&n1a, *(callees.begin()));
  }
  EXPECT_FALSE(cg.removeEdge(n1Name, n1Name));
  EXPECT_TRUE(cg.removeEdge(n1a, n1a));
  EXPECT_FALSE(cg.removeEdge(n1a, n1a));
}


TEST(Callgraph, edgeMetaData) {
  metacg::Callgraph cg;

  std::string caller("caller");
  std::string callee("callee");
  // insert always inserts a new node
  auto& callerNode = cg.insert(caller);
  auto& calleeNode = cg.insert(callee);

  cg.addEdge(callerNode, calleeNode);

  auto md = std::make_unique<metacg::OverrideMD>();
  auto clonedMD = md->clone();
  cg.addEdgeMetaData(callerNode, calleeNode, std::move(clonedMD));


  auto& edgeMDContainer = cg.getAllEdgeMetaData(callerNode, calleeNode);

  EXPECT_TRUE(edgeMDContainer.count(metacg::OverrideMD::key) == 1);
  EXPECT_TRUE(edgeMDContainer.count(metacg::MetaData::key) == 0);
}

// Ported from the removed PGIS test suite (pgis/test/unit/CallgraphTest.cpp)
TEST(Callgraph, OnlyMainCG) {
  metacg::Callgraph c;
  ASSERT_TRUE(c.isEmpty());
  ASSERT_EQ(nullptr, c.getMain());
  auto n = &c.insert("main");
  ASSERT_FALSE(c.isEmpty());
  ASSERT_EQ(n->getId(), c.getMain()->getId());
  ASSERT_EQ(n->getId(), c.getSingleNode("main")->getId());
  ASSERT_EQ(n->getId(), (*(c.getNodes().begin())).get()->getId());
  ASSERT_EQ(true, c.hasNode("main"));
  ASSERT_EQ(1, c.size());
}

// Ported from the removed PGIS test suite (pgis/test/unit/CallgraphTest.cpp)
TEST(Callgraph, ClearEmptiesGraph) {
  metacg::Callgraph c;
  ASSERT_TRUE(c.isEmpty());
  c.insert("main");
  ASSERT_FALSE(c.isEmpty());
  ASSERT_TRUE(c.hasNode("main"));
  c.clear();
  ASSERT_TRUE(c.isEmpty());
  ASSERT_EQ(nullptr, c.getMain());
}

TEST(Callgraph, clearResetsAllState) {
  metacg::Callgraph cg;
  auto& mainNode = cg.insert("main");
  auto& child = cg.insert("child");
  cg.insert("child");
  cg.addEdge(mainNode, child);
  // Populate the cached main node, so clear() has to reset it
  ASSERT_NE(cg.getMain(), nullptr);
  ASSERT_TRUE(cg.hasDuplicateNames());

  cg.clear();

  EXPECT_EQ(cg.size(), 0);
  EXPECT_EQ(cg.getMain(), nullptr);
  EXPECT_FALSE(cg.hasNode("main"));
  EXPECT_FALSE(cg.hasNode("child"));
  EXPECT_FALSE(cg.hasDuplicateNames());
  EXPECT_TRUE(cg.getEdges().empty());

  // The graph is usable again, node IDs start from zero
  auto& newNode = cg.insert("child");
  EXPECT_EQ(newNode.getId(), 0);
  EXPECT_FALSE(cg.hasDuplicateNames());
  EXPECT_TRUE(cg.getCallees(newNode).empty());
  EXPECT_TRUE(cg.getCallers(newNode).empty());
}

TEST(Callgraph, getNodesInInsertionOrder) {
  metacg::Callgraph cg;
  auto& n0 = cg.insert("first");
  auto& n1 = cg.insert("second");
  auto& n2 = cg.insert("third");

  const auto& nodes = cg.getNodes();
  ASSERT_EQ(nodes.size(), 3);
  EXPECT_EQ(nodes[0].get(), &n0);
  EXPECT_EQ(nodes[1].get(), &n1);
  EXPECT_EQ(nodes[2].get(), &n2);
  // The index in the container is the node ID
  for (size_t i = 0; i < nodes.size(); ++i) {
    EXPECT_EQ(nodes[i]->getId(), i);
  }
}

TEST(Callgraph, getNodeOutOfRange) {
  metacg::Callgraph cg;
  // Empty graph: ID 0 equals size() and must not be accessed
  EXPECT_EQ(cg.getNode(0), nullptr);

  auto& n0 = cg.insert("foo");
  auto& n1 = cg.insert("bar");
  EXPECT_EQ(cg.getNode(0), &n0);
  EXPECT_EQ(cg.getNode(1), &n1);
  EXPECT_EQ(cg.getNode(2), nullptr);
  EXPECT_EQ(cg.getNode(100), nullptr);
}

TEST(Callgraph, getSingleNode) {
  metacg::Callgraph cg;
  // Unknown name
  EXPECT_EQ(cg.getSingleNode("foo"), nullptr);

  auto& node = cg.insert("foo");
  EXPECT_EQ(cg.getSingleNode("foo"), &node);
  EXPECT_EQ(cg.getSingleNode("bar"), nullptr);

  // More than one node with this name
  cg.insert("foo");
  EXPECT_EQ(cg.getSingleNode("foo"), nullptr);
}
}  // namespace

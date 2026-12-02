#ifndef __BINARY_TREE_H__
#define __BINARY_TREE_H__

#include <string>
#include <vector>

struct TreeNode {
  int val;
  TreeNode* left;
  TreeNode* right;
  TreeNode(int v) : val(v), left(nullptr), right(nullptr) {}
  ~TreeNode();

  std::string ToString() const;
};

std::ostream& operator<<(std::ostream& os, const TreeNode& node);

//! Serialize/deserialize a binary tree to/from a string.
class TreeCodec {
public:
  std::string Serialize(TreeNode* root);
  TreeNode* Deserialize(std::string data);

private:
  static constexpr int null = 0x3F3F3F3F;
};

TreeNode* build_binary_tree(const std::vector<int>& arr);
bool is_balanced_tree(TreeNode* root);
bool is_balanced_tree_bottom_up(TreeNode* root);

#endif  // __BINARY_TREE_H__
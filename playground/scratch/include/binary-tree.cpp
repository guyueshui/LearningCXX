#include "binary-tree.h"
#include "macros.h"

#include <algorithm>
#include <cmath>
#include <iostream>
#include <map>
#include <memory>
#include <queue>
#include <sstream>
#include <string>
#include <vector>

using std::queue;
using std::string;
using std::vector;

TreeNode::~TreeNode() {
  PRINT_PRETTY_FUNC(std::to_string(val).data());
  if (left) {
    delete left;
    left = nullptr;
  }
  if (right) {
    delete right;
    right = nullptr;
  }
}

std::string TreeNode::ToString() const {
  std::ostringstream os;
  os << *this;
  return os.str();
}

// Build a binary tree from a array.
TreeNode* build_binary_tree(const vector<int>& arr) {
  if (arr.empty()) return nullptr;
  auto root = new TreeNode(arr[0]);
  queue<TreeNode*> ptr_q;
  ptr_q.push(root);
  for (int i = 1; !ptr_q.empty() && i < arr.size(); i += 2) {
    auto p = ptr_q.front();
    ptr_q.pop();
    if (arr[i] != -1) {
      p->left = new TreeNode(arr[i]);
      ptr_q.push(p->left);
    }
    if (i + 1 < arr.size() && arr[i + 1] != -1) {
      p->right = new TreeNode(arr[i + 1]);
      ptr_q.push(p->right);
    }
  }
  return root;
}

int calc_tree_height(const TreeNode* root) {
  if (!root) return 0;
  int lh = calc_tree_height(root->left);
  int rh = calc_tree_height(root->right);
  return 1 + std::max(lh, rh);
}

bool is_balanced_tree(TreeNode* root) {
  if (!root) return true;
  int lh = calc_tree_height(root->left);
  int rh = calc_tree_height(root->right);
  if (std::abs(lh - rh) > 1) return false;
  return is_balanced_tree(root->left) && is_balanced_tree(root->right);
}

int judge_tree_height(TreeNode* root) {
  if (!root) return 0;
  int lh = judge_tree_height(root->left);
  if (lh == -1) return -1;
  int rh = judge_tree_height(root->right);
  // Note this: when calc tree height, we can do one more thing together
  // that is judging the balance of the tree.
  if (rh == -1 || std::abs(lh - rh) > 1) return -1;
  return 1 + std::max(lh, rh);
}

bool is_balanced_tree_bottom_up(TreeNode* root) { return judge_tree_height(root) >= 0; }

std::string TreeCodec::Serialize(TreeNode* root) {
  std::string ans;
  queue<TreeNode*> q;
  q.push(root);
  // layer tranverse
  while (!q.empty()) {
    auto p = q.front();
    q.pop();
    if (p) {
      ans += std::to_string(p->val);
      ans += ',';
      q.push(p->left);
      q.push(p->right);
    } else {
      ans += "#,";
    }
  }
  // pop duplicated null from end
  while (ans.size() >= 2 && ans[ans.size() - 2] == '#' && ans[ans.size() - 1] == ',') {
    ans.resize(ans.size() - 2);
  }
  // remove tail comma
  if (!ans.empty()) ans.pop_back();
  return ans;
}

TreeNode* TreeCodec::Deserialize(std::string data) {
  if (data.empty()) return nullptr;
  data.push_back(',');  // 末尾添加逗号方便迭代

  std::stringstream stm(data);

  auto consume = [](std::stringstream& ss) -> TreeNode* {
    std::string token;
    if (getline(ss, token, ',')) {
      if (token == "#") return nullptr;
      return new TreeNode(std::stoi(token));
    }
    return nullptr;
  };

  TreeNode* root = consume(stm);
  queue<TreeNode*> q;
  q.push(root);
  while (!q.empty()) {
    auto p = q.front();
    q.pop();

    if ((p->left = consume(stm))) q.push(p->left);
    if ((p->right = consume(stm))) q.push(p->right);
  }
  return root;
}

////////////////////////////////////////////////////////////////////////////////
namespace AGC { // AI 生成的画一棵二叉树的代码
/* ---------------------------------------------------------------------
 *  用法：
 *    printTree(root);        // 节点有 val / left / right 三个成员即可
 *
 *    // 字段名不同、或节点是指针包装类型时，自己传三个函数：
 *    printTreeImpl(root,
 *        [](const Nd* p){ return p->data; },   // 取显示值，可返回任意可 << 的类型
 *        [](const Nd* p){ return p->lc;   },   // 取左孩子
 *        [](const Nd* p){ return p->rc;   });  // 取右孩子
 *
 *  空指针 / 空树安全。
 * ------------------------------------------------------------------- */
// ---- 取值辅助：把"任意节点句柄"变成可作 map 键的唯一标识 ----
//   裸指针 -> 原样；shared_ptr / unique_ptr / weak_ptr -> .get()
template <class P> const void* nodeKey(const P& p) { return (const void*)p; }
template <class T>
const void* nodeKey(const std::shared_ptr<T>& p) { return (const void*)p.get(); }
template <class T>
const void* nodeKey(const std::unique_ptr<T>& p) { return (const void*)p.get(); }
template <class T>
const void* nodeKey(const std::weak_ptr<T>& p)   { return (const void*)p.lock().get(); }
// =====================================================================
//  正立居中打印
//
//  布局必须同时满足三条性质，缺一条画面就会"歪"：
//    ① 左子树全部在父节点左边，右子树全部在父节点右边
//    ② 父节点的列 = 左右孩子列的中点（斜线才正对父节点下方）
//    ③ 父子列差恒为 HALF（斜线长度一致，疏密均匀）
//
//  做法：
//    · 用"中序序号"给每个节点一个天然有序列：左子树 < 父 < 右子树，保证①；
//    · 父节点最后取两个孩子中点，保证②；
//    · 若中序序号间距为 2*HALF，兄弟间隔 2*HALF，中点恰好落在整数列，
//      且与每个孩子相隔 HALF，保证③。
//    · 只有单侧孩子的节点，中序中点无意义，直接按 HALF 贴到孩子旁边。
// =====================================================================
template <class NodePtr, class GetVal, class GetL, class GetR>
void printTreeImpl(NodePtr root, GetVal getVal, GetL getL, GetR getR,
                   std::ostream& os = std::cout) {
    if (!root) { os << "(empty tree)" << std::endl; return; }
    auto toStr = [&](NodePtr n) {
        std::ostringstream t; t << getVal(n); return t.str();
    };
    // ---- 1. 收集：树高 + 每个节点的显示文本 ----
    int height = 0;
    std::map<const void*, std::string> txt;      // 节点标识 -> 显示文本
    [&](this auto&& sniff, NodePtr n, int d) {
        if (!n) return;
        height = std::max(height, d + 1);
        txt[nodeKey(n)] = toStr(n);
        sniff(getL(n), d + 1);
        sniff(getR(n), d + 1);
    }(root, 0);
    // ---- 2. 布局 ----
    //   HALF：父子列差。文字较宽（长字符串）时相应加大，避免同层粘连。
    int maxW = 1;
    for (std::map<const void*, std::string>::iterator it = txt.begin(); it != txt.end(); ++it)
        maxW = std::max(maxW, (int)it->second.size());
    //  可调参数
    //    CHILD：单侧孩子的列偏移（决定那一段斜线画几行）
    //    GAP  ：左右两棵子树之间至少留的空格数（决定同级分叉的平缓程度）
    const int CHILD = 2;
    const int GAP   = 4;
    //  布局规则：
    //    ① 左右子树互不交叠（跨层也不行）——由轮廓保证
    //    ② 父子列差 = CHILD（单侧孩子）或分叉跨度的一半（双侧孩子）
    //    ③ 斜线行数 = 列差 - 1，逐行横向移动 1 格
    //
    //  于是层级越高、子树越宽，分叉就越平缓，和期望输出一致。
    std::map<const void*, int> col;
    (void)maxW;
    // ===== 轮廓法：保证左子树整体在左、右子树整体在右（跨层也不交叠）=====
    //   profL/profR：子树相对自身根节点的左右轮廓，下标是相对层数
    std::map<const void*, std::vector<int> > profL, profR;
    std::map<const void*, int> offL, offR;          // 孩子相对父的列偏移
    auto buildProfile = [&](this auto&& buildProfile, NodePtr n) {
        if (!n) return;
        NodePtr l = getL(n), r = getR(n);
        buildProfile(l);
        buildProfile(r);
        const int w = (int)txt[nodeKey(n)].size();
        std::vector<int> L(1, -(w - 1) / 2), R(1, w / 2);
        if (l && r) {
            // 让左子树的右轮廓与右子树的左轮廓至少隔 1 格
            const std::vector<int>& lR = profR[nodeKey(l)];
            const std::vector<int>& rL = profL[nodeKey(r)];
            int need = 2;                            // 最小间隔
            size_t dep = std::max(lR.size(), rL.size());
            for (size_t k = 0; k < dep; ++k) {
                int lr = (k < lR.size()) ? lR[k] : 0;
                int rl = (k < rL.size()) ? rL[k] : 0;
                need = std::max(need, lr - rl + GAP);
            }
            int half = need / 2;
            int right = need - half;                 // 左右不对称时，右侧多 1
            offL[nodeKey(n)] = -half;
            offR[nodeKey(n)] =  right;
            size_t d2 = dep + 1;
            L.resize(d2, 0); R.resize(d2, 0);
            L[0] = -(w - 1) / 2; R[0] = w / 2;
            for (size_t k = 0; k < lR.size(); ++k) {
                L[k + 1] = std::min(L[k + 1], profL[nodeKey(l)][k] - half);
                R[k + 1] = std::max(R[k + 1], lR[k] - half);
            }
            for (size_t k = 0; k < rL.size(); ++k) {
                L[k + 1] = std::min(L[k + 1], rL[k] + right);
                R[k + 1] = std::max(R[k + 1], profR[nodeKey(r)][k] + right);
            }
        } else if (l) {
            int d = CHILD;                 // 单侧孩子：固定偏移
            offL[nodeKey(n)] = -d;
            const std::vector<int>& cl = profL[nodeKey(l)];
            const std::vector<int>& cr = profR[nodeKey(l)];
            size_t d2 = cl.size() + 1;
            L.resize(d2, 0); R.resize(d2, 0);
            L[0] = -(w - 1) / 2; R[0] = w / 2;
            for (size_t k = 0; k < cl.size(); ++k) {
                L[k + 1] = cl[k] - d;
                R[k + 1] = cr[k] - d;
            }
        } else if (r) {
            int d = CHILD;                 // 单侧孩子：固定偏移
            offR[nodeKey(n)] = d;
            const std::vector<int>& cl = profL[nodeKey(r)];
            const std::vector<int>& cr = profR[nodeKey(r)];
            size_t d2 = cl.size() + 1;
            L.resize(d2, 0); R.resize(d2, 0);
            L[0] = -(w - 1) / 2; R[0] = w / 2;
            for (size_t k = 0; k < cl.size(); ++k) {
                L[k + 1] = cl[k] + d;
                R[k + 1] = cr[k] + d;
            }
        }
        profL[nodeKey(n)] = L;
        profR[nodeKey(n)] = R;
    };
    buildProfile(root);
    //  摊成绝对列
    auto place = [&](this auto&& place, NodePtr n, int c) {
        if (!n) return;
        col[nodeKey(n)] = c;
        NodePtr l = getL(n), r = getR(n);
        if (l) place(l, c + offL[nodeKey(n)]);
        if (r) place(r, c + offR[nodeKey(n)]);
    };
    place(root, 0);
    // ---- 3. 画布尺寸（按文字真实左右边界，长字符串也不会溢出）----
    int minCol = 0, maxCol = 0;
    for (std::map<const void*, int>::iterator it = col.begin(); it != col.end(); ++it) {
        const std::string& s = txt[it->first];
        minCol = std::min(minCol, it->second - (int)s.size() / 2);
        maxCol = std::max(maxCol, it->second + ((int)s.size() - 1) / 2);
    }
    const int pad   = 3;
    const int width = maxCol - minCol + 2 * pad + 2;
    const int shift = pad - minCol;                          // 整体平移，左边留白
    auto cx = [&](NodePtr n) { return col[nodeKey(n)] + shift; };
    std::vector<std::string> canvas(2 * height - 1, std::string(width, ' '));
    // ---- 4. 画节点和连线（多行斜线版）----
    //   期望格式的关键：父子之间不只是「一个斜线」，而是把整段横向跨度
    //   摊成多行阶梯，例如根 3 到孩子 2 列差 6 -> 画 5 行斜线：
    //       row1 /@8
    //       row2 /@7
    //       row3 /@6
    //       row4 /@5
    //       row5 /@4
    //       row6  2@3
    //   规则：斜线行数 = |父列 - 子列| - 1，每行横向移动 1 格。
    //   于是每层的屏幕行距 = 1 + 该层孩子的斜线行数（取最大值）。
    //  每层的屏幕行号：同一层的节点必须在同一行，
    //  行距 = 1 + 该层"所有节点中最大的斜线行数"，这样图形才不会错层。
    std::map<const void*, int> rowOf;
    //  按层收集
    std::vector<std::vector<NodePtr> > levelNodes;
    [&](this auto&& colByLevel, NodePtr n, int d) {
        if (!n) return;
        if ((int)levelNodes.size() <= d) levelNodes.resize(d + 1);
        levelNodes[d].push_back(n);
        colByLevel(getL(n), d + 1);
        colByLevel(getR(n), d + 1);
    }(root, 0);
    //  第 d 层的行号 = 前面各层行距累加
    int curRow = 0;
    for (size_t d = 0; d < levelNodes.size(); ++d) {
        for (size_t i = 0; i < levelNodes[d].size(); ++i)
            rowOf[nodeKey(levelNodes[d][i])] = curRow;
        // 这一层每个节点的孩子，斜线需要几行；取最大值
        int slant = 1;
        for (size_t i = 0; i < levelNodes[d].size(); ++i) {
            NodePtr n = levelNodes[d][i];
            NodePtr l = getL(n), r = getR(n);
            if (l) slant = std::max(slant, std::abs(cx(l) - cx(n)) - 1);
            if (r) slant = std::max(slant, std::abs(cx(r) - cx(n)) - 1);
        }
        slant = std::max(1, slant);
        curRow += 1 + slant;                    // 下一层的起始行
    }
    //  总行数
    int totalRows = 1;
    for (std::map<const void*, int>::iterator it = rowOf.begin(); it != rowOf.end(); ++it)
        totalRows = std::max(totalRows, it->second + 1);
    std::vector<std::string> canvas2(totalRows, std::string(width, ' '));
    auto draw = [&](this auto&& draw, NodePtr n) {
        if (!n) return;
        const int c   = cx(n);
        const int row = rowOf[nodeKey(n)];
        // 节点文字
        const std::string& s = txt[nodeKey(n)];
        int start = c - (int)s.size() / 2;
        for (int i = 0; i < (int)s.size(); ++i) {
            int p = start + i;
            if (p >= 0 && p < width && row < (int)canvas2.size()) canvas2[row][p] = s[i];
        }
        NodePtr l = getL(n), r = getR(n);
        // 画一条斜线：从父节点旁出发，逐行移动 1 格，最后到达子节点上方
        auto slant = [&](NodePtr ch, char mark) {
            const int cc = cx(ch);
            const int childRow = rowOf[nodeKey(ch)];
            int dir = (cc > c) ? 1 : -1;
            int col = c + dir;                      // 第一行的斜线列
            for (int rr = row + 1; rr < childRow; ++rr) {
                if (rr >= 0 && rr < (int)canvas2.size() && col >= 0 && col < width)
                    canvas2[rr][col] = mark;
                col += dir;
            }
        };
        if (l) slant(l, '/');
        if (r) slant(r, '\\');
        draw(l);
        draw(r);
    };
    draw(root);
    // ---- 5. 输出：只裁右侧空白，保留左侧缩进 ----
    for (size_t row = 0; row < canvas2.size(); ++row) {
        size_t e = canvas2[row].find_last_not_of(' ');
        if (e == std::string::npos) { os << "\n"; continue; }
        os << canvas2[row].substr(0, e + 1) << "\n";
    }
}
// -------- 便捷入口：节点有 val / left / right 三个成员即可 --------
template <class T>
void printTree(const T* root) {
    printTreeImpl(root,
        [](const T* n) { return n->val;   },
        [](const T* n) { return n->left;  },
        [](const T* n) { return n->right; });
}
}
// cout << *root
std::ostream& operator<<(std::ostream& os, const TreeNode& node) {
  AGC::printTreeImpl(&node,
    [](const TreeNode* n) { return n->val; },
    [](const TreeNode* n) { return n->left; },
    [](const TreeNode* n) { return n->right; }, os);
  return os;
}

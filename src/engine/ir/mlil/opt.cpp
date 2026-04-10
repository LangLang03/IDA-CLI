#include "engine/mlil_opt.h"

#include <cstdint>

#include "engine/mlil_ssa.h"

namespace engine::mlil {

namespace {

bool is_imm(const MlilExpr& expr, std::uint64_t& value) {
    if (expr.kind != MlilExprKind::kImm) {
        return false;
    }
    value = expr.imm;
    return true;
}

std::uint64_t mask_for_bits(std::size_t bits) {
    if (bits == 0) {
        return 0;
    }
    if (bits >= 64) {
        return ~static_cast<std::uint64_t>(0);
    }
    return (static_cast<std::uint64_t>(1) << bits) - 1;
}

std::uint64_t mask_for_size(std::size_t size) {
    if (size == 0) {
        return ~static_cast<std::uint64_t>(0);
    }
    return mask_for_bits(size * 8);
}

std::int64_t sign_extend(std::uint64_t value, std::size_t bits) {
    if (bits == 0 || bits >= 64) {
        return static_cast<std::int64_t>(value);
    }
    const std::uint64_t shift = 64 - bits;
    return static_cast<std::int64_t>(value << shift) >> shift;
}

MlilExpr with_size(MlilExpr expr, std::size_t size) {
    if (expr.size == 0) {
        expr.size = size;
    }
    return expr;
}

bool fold_binary(const MlilExpr& expr, std::uint64_t lhs, std::uint64_t rhs, std::uint64_t& out) {
    switch (expr.op) {
        case MlilOp::kAdd:
            out = lhs + rhs;
            return true;
        case MlilOp::kSub:
            out = lhs - rhs;
            return true;
        case MlilOp::kMul:
            out = lhs * rhs;
            return true;
        case MlilOp::kDiv:
            if (rhs == 0) {
                return false;
            }
            out = lhs / rhs;
            return true;
        case MlilOp::kMod:
            if (rhs == 0) {
                return false;
            }
            out = lhs % rhs;
            return true;
        case MlilOp::kAnd:
            out = lhs & rhs;
            return true;
        case MlilOp::kOr:
            out = lhs | rhs;
            return true;
        case MlilOp::kXor:
            out = lhs ^ rhs;
            return true;
        case MlilOp::kShl:
            out = lhs << rhs;
            return true;
        case MlilOp::kShr:
            out = lhs >> rhs;
            return true;
        case MlilOp::kSar:
            out = static_cast<std::uint64_t>(static_cast<std::int64_t>(lhs) >> rhs);
            return true;
        case MlilOp::kRor: {
            if (rhs == 0) {
                out = lhs;
                return true;
            }
            const std::size_t bits = expr.size ? expr.size * 8 : 64;
            const std::size_t rot = bits ? (rhs % bits) : 0;
            if (rot == 0) {
                out = lhs;
                return true;
            }
            out = (lhs >> rot) | (lhs << (bits - rot));
            return true;
        }
        case MlilOp::kEq:
            out = (lhs == rhs) ? 1 : 0;
            return true;
        case MlilOp::kNe:
            out = (lhs != rhs) ? 1 : 0;
            return true;
        case MlilOp::kLt:
            out = (sign_extend(lhs, expr.size * 8) < sign_extend(rhs, expr.size * 8)) ? 1 : 0;
            return true;
        case MlilOp::kLe:
            out = (sign_extend(lhs, expr.size * 8) <= sign_extend(rhs, expr.size * 8)) ? 1 : 0;
            return true;
        case MlilOp::kGt:
            out = (sign_extend(lhs, expr.size * 8) > sign_extend(rhs, expr.size * 8)) ? 1 : 0;
            return true;
        case MlilOp::kGe:
            out = (sign_extend(lhs, expr.size * 8) >= sign_extend(rhs, expr.size * 8)) ? 1 : 0;
            return true;
        default:
            return false;
    }
}

bool fold_unary(const MlilExpr& expr, std::uint64_t value, std::uint64_t& out) {
    switch (expr.op) {
        case MlilOp::kNot:
            out = ~value;
            return true;
        case MlilOp::kNeg:
            out = static_cast<std::uint64_t>(-static_cast<std::int64_t>(value));
            return true;
        case MlilOp::kAbs: {
            const std::int64_t signed_value = static_cast<std::int64_t>(value);
            out = static_cast<std::uint64_t>(signed_value < 0 ? -signed_value : signed_value);
            return true;
        }
        default:
            return false;
    }
}

bool simplify_op(MlilExpr& expr) {
    if (expr.kind != MlilExprKind::kOp || expr.args.empty()) {
        return false;
    }

    bool changed = false;
    for (auto& arg : expr.args) {
        changed |= simplify_op(arg);
    }

    const std::size_t size = expr.size;
    const std::uint64_t mask = mask_for_size(size);

    if (expr.args.size() == 1) {
        std::uint64_t value = 0;
        if (is_imm(expr.args[0], value)) {
            std::uint64_t out = 0;
            if (fold_unary(expr, value, out)) {
                MlilExpr folded;
                folded.kind = MlilExprKind::kImm;
                folded.size = size;
                folded.imm = out & mask;
                expr = std::move(folded);
                return true;
            }
        }
        return changed;
    }

    if (expr.args.size() == 2) {
        std::uint64_t lhs = 0;
        std::uint64_t rhs = 0;
        const bool lhs_imm = is_imm(expr.args[0], lhs);
        const bool rhs_imm = is_imm(expr.args[1], rhs);
        if (lhs_imm && rhs_imm && size > 0 && size <= 8) {
            lhs &= mask;
            rhs &= mask;
            std::uint64_t out = 0;
            if (fold_binary(expr, lhs, rhs, out)) {
                MlilExpr folded;
                folded.kind = MlilExprKind::kImm;
                folded.size = size;
                folded.imm = out & mask;
                expr = std::move(folded);
                return true;
            }
        }

        if (rhs_imm) {
            if ((expr.op == MlilOp::kAdd || expr.op == MlilOp::kSub) && rhs == 0) {
                expr = with_size(std::move(expr.args[0]), size);
                return true;
            }
            if ((expr.op == MlilOp::kMul) && rhs == 1) {
                expr = with_size(std::move(expr.args[0]), size);
                return true;
            }
            if ((expr.op == MlilOp::kMul) && rhs == 0) {
                expr.kind = MlilExprKind::kImm;
                expr.imm = 0;
                expr.args.clear();
                expr.size = size;
                return true;
            }
            if ((expr.op == MlilOp::kAnd) && rhs == 0) {
                expr.kind = MlilExprKind::kImm;
                expr.imm = 0;
                expr.args.clear();
                expr.size = size;
                return true;
            }
            if ((expr.op == MlilOp::kOr || expr.op == MlilOp::kXor) && rhs == 0) {
                expr = with_size(std::move(expr.args[0]), size);
                return true;
            }
        }
    }

    return changed;
}

bool replace_var_in_expr(MlilExpr& expr, const VarRef& target, const MlilExpr& replacement) {
    bool changed = false;
    if (expr.kind == MlilExprKind::kVar) {
        if (expr.var.name == target.name && expr.var.version == target.version) {
            const std::size_t size = expr.size;
            expr = replacement;
            if (expr.size == 0) {
                expr.size = size;
            }
            return true;
        }
    }
    for (auto& arg : expr.args) {
        changed |= replace_var_in_expr(arg, target, replacement);
    }
    return changed;
}

bool replace_var_in_stmt(MlilStmt& stmt, const VarRef& target, const MlilExpr& replacement) {
    bool changed = false;
    changed |= replace_var_in_expr(stmt.expr, target, replacement);
    changed |= replace_var_in_expr(stmt.target, target, replacement);
    changed |= replace_var_in_expr(stmt.condition, target, replacement);
    return changed;
}

bool propagate_copies(Function& function, const MlilSsaDefUse& defuse) {
    bool changed = false;
    for (const auto& [key, def_site] : defuse.defs) {
        if (key.name.empty() || key.version < 0) {
            continue;
        }
        if (def_site.is_phi) {
            continue;
        }
        if (def_site.block_index >= function.blocks.size()) {
            continue;
        }
        auto& block = function.blocks[def_site.block_index];
        if (def_site.inst_index >= block.instructions.size()) {
            continue;
        }
        auto& inst = block.instructions[def_site.inst_index];
        if (def_site.stmt_index >= inst.stmts.size()) {
            continue;
        }
        const auto& stmt = inst.stmts[def_site.stmt_index];
        if (stmt.kind != MlilStmtKind::kAssign) {
            continue;
        }
        if (stmt.var.name.empty() || stmt.var.version < 0) {
            continue;
        }
        if (!(stmt.expr.kind == MlilExprKind::kImm || stmt.expr.kind == MlilExprKind::kVar)) {
            continue;
        }
        if (stmt.expr.kind == MlilExprKind::kVar &&
            stmt.expr.var.name == stmt.var.name &&
            stmt.expr.var.version == stmt.var.version) {
            continue;
        }
        auto uses_it = defuse.uses.find(key);
        if (uses_it == defuse.uses.end()) {
            continue;
        }
        const MlilExpr replacement = stmt.expr;
        for (const auto& use_site : uses_it->second) {
            if (use_site.block_index >= function.blocks.size()) {
                continue;
            }
            auto& use_block = function.blocks[use_site.block_index];
            if (use_site.is_phi) {
                if (use_site.stmt_index >= use_block.phis.size()) {
                    continue;
                }
                auto& phi = use_block.phis[use_site.stmt_index];
                changed |= replace_var_in_expr(phi.expr, stmt.var, replacement);
                continue;
            }
            if (use_site.inst_index >= use_block.instructions.size()) {
                continue;
            }
            auto& use_inst = use_block.instructions[use_site.inst_index];
            if (use_site.stmt_index >= use_inst.stmts.size()) {
                continue;
            }
            auto& use_stmt = use_inst.stmts[use_site.stmt_index];
            changed |= replace_var_in_stmt(use_stmt, stmt.var, replacement);
        }
    }
    return changed;
}

bool fold_constants(Function& function) {
    bool changed = false;
    for (auto& block : function.blocks) {
        for (auto& phi : block.phis) {
            changed |= simplify_op(phi.expr);
        }
        for (auto& inst : block.instructions) {
            for (auto& stmt : inst.stmts) {
                changed |= simplify_op(stmt.expr);
                changed |= simplify_op(stmt.target);
                changed |= simplify_op(stmt.condition);
            }
        }
    }
    return changed;
}

bool eliminate_dead_defs(Function& function, const MlilSsaDefUse& defuse) {
    bool changed = false;
    for (auto& block : function.blocks) {
        if (!block.phis.empty()) {
            std::vector<MlilStmt> kept;
            kept.reserve(block.phis.size());
            for (auto& phi : block.phis) {
                VarRefKey key{phi.var.name, phi.var.version};
                if (phi.var.name.empty() || phi.var.version < 0 || defuse.uses.find(key) != defuse.uses.end()) {
                    kept.push_back(std::move(phi));
                } else {
                    changed = true;
                }
            }
            block.phis = std::move(kept);
        }
        for (auto& inst : block.instructions) {
            if (inst.stmts.empty()) {
                continue;
            }
            std::vector<MlilStmt> kept;
            kept.reserve(inst.stmts.size());
            for (auto& stmt : inst.stmts) {
                if (stmt.kind == MlilStmtKind::kAssign && !stmt.var.name.empty() && stmt.var.version >= 0) {
                    VarRefKey key{stmt.var.name, stmt.var.version};
                    if (defuse.uses.find(key) == defuse.uses.end()) {
                        changed = true;
                        continue;
                    }
                }
                kept.push_back(std::move(stmt));
            }
            inst.stmts = std::move(kept);
        }
    }
    return changed;
}

bool has_ssa(const Function& function) {
    for (const auto& block : function.blocks) {
        if (!block.phis.empty()) {
            return true;
        }
        for (const auto& inst : block.instructions) {
            if (!inst.stmts.empty()) {
                return true;
            }
        }
    }
    return false;
}

}  // namespace

bool optimize_mlil_ssa(Function& function, const MlilOptOptions& options, std::string& error) {
    error.clear();
    if (!has_ssa(function)) {
        error = "mlil is empty; build_ssa must run first";
        return false;
    }

    bool changed = false;
    for (int iter = 0; iter < 3; ++iter) {
        bool iter_changed = false;
        if (options.copy_propagation) {
            MlilSsaDefUse defuse;
            if (!build_ssa_def_use(function, defuse, error)) {
                return false;
            }
            iter_changed |= propagate_copies(function, defuse);
        }
        if (options.fold_constants) {
            iter_changed |= fold_constants(function);
        }
        if (options.dead_code_elim) {
            MlilSsaDefUse defuse;
            if (!build_ssa_def_use(function, defuse, error)) {
                return false;
            }
            iter_changed |= eliminate_dead_defs(function, defuse);
        }
        changed |= iter_changed;
        if (!iter_changed) {
            break;
        }
    }
    return true;
}

}  // namespace engine::mlil

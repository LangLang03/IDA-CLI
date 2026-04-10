#include "engine/function_discovery.h"

#include "engine/arch/arm64/function_prologue.h"
#include "engine/xrefs.h"

#include <unordered_set>

#include "function_discovery_internal.h"

namespace engine::analysis {

namespace {

void push_unique(std::vector<std::uint64_t>& worklist,
                 std::unordered_set<std::uint64_t>& seen,
                 std::uint64_t addr) {
    if (addr == 0) {
        return;
    }
    if (seen.find(addr) != seen.end()) {
        return;
    }
    seen.insert(addr);
    worklist.push_back(addr);
}

}  // namespace

bool discover_functions_arm64(const LoadedImage& image,
                              std::uint64_t entry,
                              std::size_t max_instructions_per_function,
                              const FunctionDiscoveryOptions& options,
                              std::vector<llir::Function>& functions,
                              std::string& error) {
    functions.clear();
    error.clear();
    if (max_instructions_per_function == 0) {
        error = "max_instructions_per_function must be > 0";
        return false;
    }

    std::unordered_set<std::uint64_t> visited;
    std::unordered_set<std::uint64_t> queued;
    std::vector<std::uint64_t> worklist;
    std::vector<std::uint64_t> entry_points;
    entry_points.push_back(entry);
    entry_points.insert(entry_points.end(), options.entry_points.begin(), options.entry_points.end());
    if (options.include_symbol_entries) {
        if (options.symbols) {
            detail::collect_symbol_entry_points(*options.symbols, entry_points);
        }
    }
    if (options.include_plt_entries && options.sections) {
        detail::collect_plt_entry_points(*options.sections, options.segments, options.relocations, entry_points);
    }
    if (options.include_init_array_entries && options.sections) {
        detail::collect_init_array_entry_points(image, *options.sections, options.segments, options.binary_info,
                                                entry_points);
    }
    if (options.include_eh_frame_entries && options.eh_frame) {
        detail::collect_eh_frame_entry_points(*options.eh_frame, options.segments, entry_points);
    }
    if (options.include_dwarf_entries && options.dwarf) {
        detail::collect_dwarf_entry_points(*options.dwarf, entry_points);
    }
    if (options.include_prologue_entries && options.sections) {
        arch::arm64::collect_prologue_entry_points(image, *options.sections, options.segments, entry_points);
    }
    if (options.include_linear_sweep_entries && options.sections) {
        detail::collect_linear_sweep_entry_points(image,
                                                  *options.sections,
                                                  options.segments,
                                                  options.dwarf,
                                                  options.eh_frame,
                                                  entry_points);
    }

    for (std::uint64_t addr : entry_points) {
        push_unique(worklist, queued, addr);
    }

    while (!worklist.empty()) {
        std::uint64_t func_entry = worklist.back();
        worklist.pop_back();

        if (visited.find(func_entry) != visited.end()) {
            continue;
        }
        visited.insert(func_entry);

        llir::Function function;
        if (!llir::build_cfg_arm64(image, func_entry, max_instructions_per_function, function, error)) {
            return false;
        }
        if (options.follow_calls || options.follow_tail_jumps) {
            for (const auto& block : function.blocks) {
                for (const auto& inst : block.instructions) {
                    if (inst.branch == llir::BranchKind::kCall && !inst.targets.empty()) {
                        if (options.follow_calls) {
                            push_unique(worklist, queued, inst.targets.front());
                        }
                    }
                }
            }
        }

        if (options.include_indirect_targets && options.segments) {
            std::vector<xrefs::XrefEntry> xrefs;
            xrefs::collect_code_xrefs(image, *options.segments, function, xrefs);
            for (const auto& xref : xrefs) {
                if (xref.target == 0) {
                    continue;
                }
                if (xref.kind == xrefs::XrefKind::kCodeCallIndirect ||
                    xref.kind == xrefs::XrefKind::kCodeJumpIndirect) {
                    push_unique(worklist, queued, xref.target);
                }
            }
        }

        if (options.follow_tail_jumps) {
            std::vector<std::uint64_t> tail_targets;
            detail::collect_tailcall_entry_points(function, tail_targets);
            for (std::uint64_t addr : tail_targets) {
                push_unique(worklist, queued, addr);
            }
        }

        functions.push_back(std::move(function));
    }

    return true;
}

}  // namespace engine::analysis

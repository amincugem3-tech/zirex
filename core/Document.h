#pragma once
#include "core/Part.h"
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace zx {

struct Proposal {
    Part part;
private:
    // The ticket is bound both to the exact reviewed part and to this head.
    std::shared_ptr<const Part> head_;
    Part reviewed_;
    friend class Document;
};

// Single-writer model. Serialise calls through the owner on the UI thread.
// A saved history is plain data. Preview tickets never survive a session.
class Document {
public:
    explicit Document(Part initial = {});
    const Part& part() const { return *head_; }
    std::uint64_t revision() const { return revision_; }
    Proposal preview(const Part&) const;
    Proposal suggest(const std::string& utf8) const;
    void commit(const Proposal&);
    bool canUndo() const { return cursor_ > 0; }
    bool canRedo() const { return cursor_ + 1 < states_.size(); }
    void undo();
    void redo();

    static constexpr std::size_t historyLimit = 1024;
    struct Snapshot {
        std::uint64_t revision;
        std::size_t cursor;
        std::vector<Part> states;
    };
    Snapshot snapshot() const { return {revision_, cursor_, states_}; }
    static Document restore(Snapshot snapshot);
private:
    std::shared_ptr<const Part> head_;
    std::uint64_t revision_ = 0;
    std::size_t cursor_ = 0;
    std::vector<Part> states_;
    void moveTo(std::size_t index);
};
} // namespace zx

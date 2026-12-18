#include "core/Document.h"
#include "core/ValidatePart.h"

#include <charconv>
#include <cmath>
#include <limits>
#include <stdexcept>
#include <string_view>

namespace zx {
namespace {

constexpr auto lastRevision = std::numeric_limits<std::int64_t>::max();

void requireNext(std::uint64_t revision) {
    if (revision >= lastRevision)
        throw std::runtime_error("Revision limit reached.");
}

[[noreturn]] void badRequest() {
    throw std::runtime_error("Use one absolute thickness, for example 'Set thickness to 12 mm'.");
}

// Intentionally small offline grammar. Every token must be consumed. No
// arbitrary instructions or calls to file, network, script or commit APIs.
std::vector<std::string> tokens(std::string_view input) {
    if (input.size() > 1024) badRequest();
    std::string text;
    while (!input.empty()) {
        const auto c = static_cast<unsigned char>(input.front());
        if (input.size() >= 2 && (c == 0xdb || c == 0xd9)) {
            const unsigned v = static_cast<unsigned char>(input[1]);
            const unsigned digit = v - (c == 0xdb ? 0xb0u : 0xa0u);
            if (digit < 10) {
                text.push_back(char('0' + digit));
                input.remove_prefix(2);
                continue;
            }
        }
        if (input.starts_with("\xe2\x80\x8c")) { // Persian zero-width non-joiner
            input.remove_prefix(3);
            continue;
        }
        if (input.starts_with("٫")) {
            text.push_back('.');
            input.remove_prefix(2);
        } else if (input.starts_with("ي") || input.starts_with("ك")) {
            text += input.starts_with("ي") ? "ی" : "ک";
            input.remove_prefix(2);
        } else if (input.starts_with("،")) {
            text.push_back(' ');
            input.remove_prefix(2);
        } else {
            text.push_back(c >= 'A' && c <= 'Z' ? char(c - 'A' + 'a') : char(c));
            input.remove_prefix(1);
        }
    }

    std::vector<std::string> result;
    bool previousNumber = false, newWord = true;
    const auto end = text.find_last_not_of(" \t\r\n");
    if (end != std::string::npos && text[end] == '.') text.erase(end);
    for (char c : text) {
        if (c == ' ' || c == '\t' || c == '\n' || c == '\r') {
            newWord = true;
            continue;
        }
        const bool number = (c >= '0' && c <= '9') || c == '.';
        if (newWord || previousNumber != number) result.emplace_back();
        result.back().push_back(c);
        previousNumber = number;
        newWord = false;
    }
    return result;
}

double parseThickness(const std::string& utf8, double current) {
    const auto terms = tokens(utf8);
    std::size_t i = 0;
    auto take = [&](std::string_view word) {
        if (i == terms.size() || terms[i] != word) return false;
        ++i;
        return true;
    };
    auto expect = [&](std::string_view word) { if (!take(word)) badRequest(); };
    auto amount = [&]() {
        if (i == terms.size()) badRequest();
        const auto& token = terms[i++];
        double value = 0;
        const auto end = token.data() + token.size();
        const auto [pos, ec] = std::from_chars(token.data(), end, value, std::chars_format::fixed);
        if (ec != std::errc{} || pos != end || !std::isfinite(value) || value <= 0) badRequest();
        if (take("cm") || take("سانتیمتر")) return value * 10;
        if (take("m") || take("متر")) return value * 1000;
        if (take("in") || take("inch") || take("inches") || take("اینچ")) return value * 25.4;
        if (take("میلی")) expect("متر");
        else if (!take("mm") && !take("میلیمتر") && !take("millimeter")) take("millimeters");
        return value;
    };
    const bool fa = take("ضخامت");
    if (fa) {
        if (take("این") && !take("صفحه")) expect("قطعه");
        take("را");
    } else {
        if (!take("set")) take("change");
        take("the");
        expect("thickness");
    }
    if (take(fa ? "از" : "from")) {
        const double before = amount();
        if (std::abs(before - current) > 1e-8)
            throw std::runtime_error("Starting thickness differs from the current part.");
        expect(fa ? "به" : "to");
    } else if (!take("=")) {
        take(fa ? "به" : "to");
    }
    const double target = amount();
    if (fa) {
        if (take("تغییر")) {
            if (!take("بده")) expect("ده");
        } else if (!take("برسان") && !take("کن")) {
            take("بذار");
        }
        if (take("و")) {
            for (const char* term : {"قبل", "از", "ثبت", "تغییر", "حجم", "را", "نشان", "بده"})
                expect(term);
        }
    }
    if (i != terms.size()) badRequest();
    return target;
}
} // namespace

Document::Document(Part initial) : head_(std::make_shared<Part>(initial)), states_{initial} {
    validatePart(initial);
}

Proposal Document::preview(const Part& next) const {
    validatePart(next);
    Proposal result;
    result.part = result.reviewed_ = next;
    result.head_ = head_;
    return result;
}

Proposal Document::suggest(const std::string& utf8) const {
    Part next = part();
    next.thickness = parseThickness(utf8, next.thickness);
    return preview(next);
}

void Document::commit(const Proposal& proposal) {
    if (!proposal.head_ || proposal.head_ != head_)
        throw std::runtime_error("This preview expired. Preview the current part again.");
    if (proposal.part != proposal.reviewed_)
        throw std::runtime_error("The proposal changed after review. Preview it again.");
    if (part() == proposal.part) return;
    requireNext(revision_);

    // Allocate before changing the current document. A rejected edit cannot
    // erase redo history, and a failed allocation leaves the old head intact.
    auto next = std::make_shared<Part>(proposal.part);
    if (canRedo()) states_.resize(cursor_ + 1);
    states_.push_back(proposal.part);
    if (states_.size() > historyLimit) states_.erase(states_.begin());
    cursor_ = states_.size() - 1;
    head_ = std::move(next);
    ++revision_;
}

void Document::moveTo(std::size_t index) {
    requireNext(revision_);
    head_ = std::make_shared<Part>(states_.at(index));
    cursor_ = index;
    ++revision_;
}

void Document::undo() {
    if (!canUndo()) throw std::runtime_error("Nothing to undo.");
    moveTo(cursor_-1);
}

void Document::redo() {
    if (!canRedo()) throw std::runtime_error("Nothing to redo.");
    moveTo(cursor_+1);
}

Document Document::restore(Snapshot snapshot) {
    if (snapshot.states.empty() || snapshot.states.size() > historyLimit ||
        snapshot.cursor >= snapshot.states.size() || snapshot.revision > lastRevision ||
        snapshot.revision < 2*(snapshot.states.size()-1) - snapshot.cursor)
        throw std::runtime_error("Invalid document history.");
    for (const auto& p : snapshot.states) validatePart(p);
    Document result(snapshot.states[snapshot.cursor]);
    result.states_ = std::move(snapshot.states);
    result.cursor_ = snapshot.cursor;
    result.revision_ = snapshot.revision;
    return result;
}
} // namespace zx

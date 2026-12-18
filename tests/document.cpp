#include "adapters/sqlite/Project.h"
#include <chrono>
#include <cmath>
#include <fstream>
#include <iostream>
#include <limits>
#include <stdexcept>
#include <string>

namespace fs = std::filesystem;
using namespace zx;

namespace {

void check(bool ok, const char* message) {
    if (!ok) throw std::runtime_error(message);
}

template <class Func>
void rejects(Func fn) {
    try {
        fn();
    } catch (const std::runtime_error&) {
        return;
    }
    throw std::runtime_error("Invalid operation accepted");
}

void proposals() {
    Document doc;
    const auto pe = doc.suggest("Set thickness to 12mm.");
    const auto pf = doc.suggest("ضخامت را از ۱۰ به ۱۲ میلی‌متر تغییر بده");
    check(pe.part == pf.part && pf.part.thickness == 12, "English and Persian disagree");
    check(doc.suggest("ضخامت را به ۱٫۲ سانتی‌متر برسان").part.thickness == 12, "Persian cm");
    check(doc.suggest("ضخامت را به ١٢ میلی متر برسان").part.thickness == 12, "Arabic digits");
    check(doc.suggest("thickness 0.012 m").part.thickness == 12, "metres");
    check(doc.suggest("CHANGE THE THICKNESS FROM 10mm TO 2 in").part.thickness == 50.8, "inches");
    check(doc.part() == Part{} && doc.revision() == 0 && !doc.canUndo(), "Preview mutated model");
    for (const char* command : {"", "thickness nan", "thickness -3", "thickness 0 mm",
                                "thickness 12 seconds", "thickness 0.001", "thickness 10001",
                                "thickness 12 or 14", "thickness 12 + 3", "set thickness 10; save",
                                "ضخامت ۱۲ و ذخیره کن", "thickness from 8 to 12mm"})
        rejects([&] { doc.suggest(command); });
    rejects([&] { doc.suggest(std::string(4096, '0')); });
    auto tampered = pe;
    tampered.part.thickness = 24;
    rejects([&] { doc.commit(tampered); });
    rejects([&] { doc.commit(Document{}.suggest("thickness 15")); });
    rejects([&] { doc.commit(Proposal{}); });
    rejects([&] { doc.undo(); });
    doc.commit(pf);
    rejects([&] { doc.commit(pe); });
    check(doc.revision() == 1 && doc.part().thickness == 12, "Commit");
    doc.undo();
    rejects([&] { doc.commit(pe); });
    check(doc.part().thickness == 10 && doc.canRedo(), "Undo");
    doc.redo();
    check(doc.part().thickness == 12 && doc.revision() == 3, "Redo");
    doc.undo();
    doc.commit(doc.suggest("thickness 14"));
    check(!doc.canRedo(), "Branched history");
    rejects([&] { doc.redo(); });
}

void validation() {
    Document doc;
    Part p;
    p.thickness = std::numeric_limits<double>::quiet_NaN();
    rejects([&] { doc.preview(p); });
    p.thickness = std::numeric_limits<double>::infinity();
    rejects([&] { doc.preview(p); });
    p = Part{};
    p.fillet = 25;
    rejects([&] { doc.preview(p); });
    p = Part{};
    p.holes = 5;
    rejects([&] { doc.preview(p); });
    p.holes = 2;
    p.pitch = p.diameter;
    rejects([&] { doc.preview(p); });
    p.profile = Part::Profile::Cylinder;
    rejects([&] { doc.preview(p); });
    rejects([&] { Document::restore({1, 0, {}}); });
    rejects([&] { Document::restore({1, 2, {Part{}}}); });
    rejects([&] { Document::restore({1, 0, {Part{}, Part{}}}); });
    rejects([&] { Document::restore({1, 1, {p, Part{}}}); });
    for (std::size_t n = 0; n < Document::historyLimit + 7; ++n) {
        Part next = doc.part();
        next.thickness += 1;
        doc.commit(doc.preview(next));
    }
    check(doc.snapshot().states.size() == Document::historyLimit, "Bounded history");
    auto restored = Document::restore(doc.snapshot());
    check(restored.part() == doc.part(), "Full history not restorable");
}

struct Scratch {
    fs::path dir = fs::temp_directory_path() /
        ("zirex-document-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    Scratch() { check(fs::create_directory(dir), "Test directory creation failed"); }
    ~Scratch() { std::error_code ec; fs::remove_all(dir, ec); }
};

std::string bytes(const fs::path& path) {
    std::ifstream input(path, std::ios::binary);
    return std::string(std::istreambuf_iterator<char>(input), {});
}

void storage() {
    Scratch temp;
    const auto path = temp.dir / u8"صفحه ۱.zirex";
    Document doc;
    rejects([&] { loadProject(path); });
    check(!fs::exists(path), "Read created a file");
    saveProject(path, doc);
    check(loadProject(path).part() == doc.part(), "First save");
    doc.commit(doc.suggest("thickness 12"));
    Part drilled = doc.part();
    drilled.holes = 3;
    drilled.fillet = 4.25;
    doc.commit(doc.preview(drilled));
    Part sleeve = drilled;
    sleeve.holes = 1;
    sleeve.fillet = 0;
    sleeve.profile = Part::Profile::Cylinder;
    doc.commit(doc.preview(sleeve));
    doc.undo();
    const auto ticket = doc.suggest("thickness 14");
    saveProject(path, doc);
    auto reopened = loadProject(path);
    check(reopened.part() == drilled && reopened.revision() == doc.revision(), "History head");
    rejects([&] { reopened.commit(ticket); });
    reopened.redo();
    check(reopened.part() == sleeve, "Cylinder redo");
    reopened.undo();
    reopened.undo();
    reopened.undo();
    check(reopened.part() == Part{}, "Persistent undo");
    check(loadProject(path).part() == drilled, "Preview/undo escaped to disk");

    const auto verifyPreserved = [&](const fs::path& unknown) {
        const auto before = bytes(unknown);
        rejects([&] { loadProject(unknown); });
        rejects([&] { saveProject(unknown, doc); });
        check(bytes(unknown) == before, "Unknown or damaged file overwritten");
    };
    const auto bad = temp.dir / "corrupt.zirex";
    { std::ofstream out(bad, std::ios::binary); out << "user content"; }
    verifyPreserved(bad);
    fs::resize_file(bad, 0);
    verifyPreserved(bad);
    fs::copy_file(path, bad, fs::copy_options::overwrite_existing);
    // SQLite file header bytes 60..63 encode user_version in big-endian.
    { std::fstream f(bad, std::ios::binary | std::ios::in | std::ios::out); f.seekp(63); f.put(2); }
    verifyPreserved(bad);
    fs::resize_file(bad, 105);
    verifyPreserved(bad);
}
} // namespace

int main() {
    try {
        proposals();
        validation();
        storage();
        std::cout << "Document, bilingual proposals, validation, history and SQLite tests passed.\n";
        return 0;
    } catch (const std::exception& e) {
        std::cerr << e.what() << '\n';
        return 1;
    }
}

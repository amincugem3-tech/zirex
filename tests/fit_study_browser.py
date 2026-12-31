"""Optional Chromium check for the extracted exercise.

Install Playwright for Python plus Chromium. Run
python tests/fit_study_browser.py [path/to/index.html] [--chromium /path/to/chromium]
"""

import argparse
from pathlib import Path

from playwright.sync_api import sync_playwright

INDEX = Path(__file__).resolve().parents[1] / "labs" / "fit-study" / "example" / "index.html"


def check(browser, index, mode, width, capture, isolated):
    page = browser.new_page(viewport={"width": width, "height": 925}, offline=True)
    errors = []
    requests = []
    page.on("pageerror", lambda exc: errors.append(str(exc)))
    page.on("request", lambda req: requests.append(req.url))
    # For managed runners without file URL support, mount only the two
    # declared resources in memory. All external traffic stays disabled.
    origin = "https://study.test/"
    if isolated:
        files = {origin: index, origin + "viewer.js": index.parent / "viewer.js"}

        def serve(route):
            resource = files.get(route.request.url)
            if resource is None:
                errors.append(route.request.url)
                route.abort()
            else:
                route.fulfill(path=resource)

        page.route("**/*", serve)
    page.goto(origin if isolated else index.as_uri())
    view = page.locator("#viewport")

    def selection(row, diameter):
        page.wait_for_function(
            "id => document.querySelector('#viewport').dataset.rendered === id",
            arg=str(row), timeout=20000)
        assert view.get_attribute("data-engine") == mode
        assert page.locator("#diameter").text_content() == f"Ø {diameter} mm"
        for link, ext in (("cad", "zasm"), ("glb", "glb")):
            path = page.locator("#" + link).get_attribute("href")
            assert path == f"option-{row}.{ext}" and (index.parent / path).is_file()
        assert page.locator("#error").is_hidden()
        assert page.evaluate("document.documentElement.scrollWidth") <= width

    selection(4, "24.316")
    assert page.locator("#list button:disabled").count() == 3
    page.locator("#near").click()
    selection(3, "24.314")
    page.locator('button[data-index="5"]').click()
    selection(5, "24.318")
    page.locator("#best").click()
    selection(4, "24.316")
    initial = view.screenshot()
    slider = page.locator("#explode")
    slider.press("End")
    assert slider.input_value() == "100"
    view.press("ArrowRight")
    page.locator("#diameter").click()
    assert view.screenshot() != initial
    if capture and width == 1210:
        page.screenshot(path=capture, full_page=True)
    parts = page.locator("#parts")
    parts.select_option("1")
    assert view.screenshot() != initial
    page.locator("#home").click()
    assert slider.input_value() == "0" and parts.input_value() == "assembly"
    assert not errors, errors
    allowed = ("data:", "blob:", origin if isolated else "file:")
    assert all(url.startswith(allowed) for url in requests), requests
    page.close()
    print(mode, width, "passed", flush=True)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("index", type=Path, default=INDEX, nargs="?")
    parser.add_argument("--chromium")
    parser.add_argument("--isolated", action="store_true", help="Mount the two assets in memory instead of file URLs")
    parser.add_argument("--capture", type=Path, help="Save the expanded desktop view to a new PNG")
    args = parser.parse_args()
    if args.capture and (args.capture.exists() or args.capture.suffix.lower() != ".png"):
        parser.error("Choose a new PNG path")
    with sync_playwright() as pw:
        for mode, flag, widths in [("webgl2", "--enable-unsafe-swiftshader", (1210, 360, 820, 320)),
                                   ("cpu", "--disable-webgl", (1120,))]:
            browser = pw.chromium.launch(executable_path=args.chromium, args=[flag])
            try:
                for width in widths:
                    check(browser, args.index.resolve(strict=True), mode, width, args.capture, args.isolated)
            finally:
                browser.close()


if __name__ == "__main__":
    main()

"""Playwright UI test with the real C++ service and a synthesized storage agent."""
import os
from pathlib import Path
import shutil
import sys
from urllib.parse import urlsplit

from playwright.sync_api import expect, sync_playwright

from fixture import Fixture


def tab(page, name, heading=None):
    page.get_by_role("navigation", name="Dashboard").get_by_role("link", name=name, exact=True).click()
    expect(page.get_by_role("heading", level=1, name=heading or name, exact=True)).to_be_visible()


def sign_in(page, fixture):
    page.goto(fixture.origin)
    page.get_by_label("Passcode from your DataRecall terminal").fill(fixture.passcode)
    page.get_by_role("button", name="Sign in").click()
    expect(page.get_by_role("heading", level=1, name="Overview")).to_be_visible()


def start_check(page, ghost=False, visual=False):
    tab(page, "Ghost copies" if ghost else "Verification")
    if visual:
        page.get_by_label("Policy", exact=True).select_option("visual")
    page.get_by_label("authorized", exact=True).check()
    page.get_by_label("I authorize this check of the selected scopes.", exact=True).check()
    page.get_by_role("button", name="Find copies" if ghost else "Start verification").click()
    expect(page.get_by_text("Job completed", exact=True)).to_be_visible(timeout=15000)


def exercise(fixture, engine):
    fixture.enroll()
    fixture.start()
    executable = os.environ.get("DATARECALL_CHROMIUM") or None
    browser = engine.chromium.launch(executable_path=executable, headless=True)
    context = browser.new_context(viewport={"width": 1440, "height": 1040}, accept_downloads=True)
    page = context.new_page()
    errors = []
    dialogs = []
    requests = []
    page.on("pageerror", lambda error: errors.append(str(error)))
    page.on("request", lambda request: requests.append(request.url))

    def reject_dialog(dialog):
        dialogs.append(dialog.message)
        dialog.dismiss()

    page.on("dialog", reject_dialog)
    sign_in(page, fixture)
    expect(page.get_by_text("Run a verification to see scope results here.")).to_be_visible()
    assert page.evaluate("localStorage.length") == 0
    tab(page, "References")
    page.get_by_role("link", name="Skip to content").focus()
    page.keyboard.press("Enter")
    expect(page.locator("#main")).to_be_focused()
    expect(page.get_by_role("heading", level=1, name="References")).to_be_visible()
    page.get_by_label("Display name").fill("Synthetic image reference")
    page.get_by_label("Capture a perceptual fingerprint").check()
    page.get_by_role("button", name="Register or import").click()
    expect(page.get_by_text("Synthetic image reference", exact=True)).to_be_visible()

    start_check(page, ghost=True, visual=True)
    panel = page.get_by_role("heading", name="Copy search complete").locator("..")
    panel.locator("summary").click()
    expect(panel.get_by_text(fixture.exact.name, exact=False)).to_be_visible()
    expect(panel.get_by_text("Hamming distance", exact=False)).to_be_visible()
    assert panel.locator("img").count() == 0

    fixture.exact.unlink()
    fixture.visual.unlink()
    start_check(page)
    expect(page.get_by_text("100.0% of scopes verified absent for this run and policy.")).to_be_visible()
    shutil.copyfile(fixture.input, fixture.rename)
    page.reload()
    # The same local cookie survives a page reload, while the completed scan stays in SQLite.
    expect(page.get_by_role("heading", level=1, name="Verification")).to_be_visible()
    start_check(page)
    expect(page.get_by_text("! Remaining", exact=True).first).to_be_visible()
    tab(page, "Resurrection")
    expect(page.get_by_text("! Confirmed reappearance", exact=True)).to_be_visible()
    page.locator("summary").filter(has_text="Confirmed reappearance").click()
    expect(page.get_by_text("Earlier absence observation", exact=False)).to_be_visible()
    tab(page, "Storage agents")
    page.get_by_role("button", name="Check connections").click()
    expect(page.get_by_text("Connection · READY (PNG/JPEG)")).to_be_visible(timeout=15000)
    tab(page, "Data lineage")
    page.get_by_role("button", name="restored.png", exact=False).first.click()
    expect(page.locator(".inspect")).to_contain_text("restored.png")
    tab(page, "Reports")
    expect(page.get_by_role("heading", name="Scoped verification report")).to_be_visible()
    page.evaluate("window.print = () => { window.reportPrintRequested = true; }")
    page.get_by_role("button", name="Print or save PDF").click()
    assert page.evaluate("window.reportPrintRequested") is True
    pdf = page.pdf(format="A4", print_background=True)
    assert pdf.startswith(b"%PDF-") and len(pdf) > 5000
    with page.expect_download() as pending:
        page.get_by_role("link", name="Export JSON").click()
    download = pending.value
    assert download.suggested_filename.startswith("datarecall-")
    assert b'"remaining":1' in Path(download.path()).read_bytes()
    expect(page.get_by_text("Live evidence applies only", exact=False)).to_be_visible()

    fixture.stop()
    fixture.port = fixture.free_port()
    old_origin = fixture.origin
    fixture.origin = f"http://127.0.0.1:{fixture.port}"
    fixture.start_config["port"] = fixture.port
    fixture.start()
    sign_in(page, fixture)
    expect(page.get_by_text("! Remaining", exact=True).first).to_be_visible()
    screenshots = os.environ.get("DATARECALL_SCREENSHOTS")
    for width, height, label in [(1440, 1040, "desktop"), (768, 980, "tablet"), (390, 844, "mobile")]:
        page.set_viewport_size({"width": width, "height": height})
        assert page.evaluate("document.documentElement.scrollWidth <= innerWidth")
        expect(page.get_by_role("heading", level=1, name="Overview")).to_be_visible()
        if screenshots and label != "tablet":
            directory = Path(screenshots)
            directory.mkdir(parents=True, exist_ok=True)
            page.screenshot(path=str(directory / ("datarecall-" + label + ".png")), full_page=True)
    assert not errors and not dialogs, (errors, dialogs)
    allowed = {urlsplit(origin).netloc for origin in (old_origin, fixture.origin)}
    assert all(urlsplit(url).netloc in allowed for url in requests), "Unexpected browser network destination"
    context.close()
    browser.close()
    print("Browser used actual C++ evidence and verified desktop, tablet and mobile viewports.")


if __name__ == "__main__":
    with Fixture(*sys.argv[1:]) as fixture, sync_playwright() as playwright:
        exercise(fixture, playwright)

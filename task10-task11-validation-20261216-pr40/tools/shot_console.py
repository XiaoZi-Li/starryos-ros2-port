from pathlib import Path

from playwright.sync_api import sync_playwright

OUT = Path(r"E:\Study\Study\Code\Rust\OPEN_SOURCE_OS_TRAINING_CAMP\starryos-ros2-port\task10-task11-validation-20261216-pr40\console-screenshot.png")

with sync_playwright() as p:
    browser = p.chromium.launch(channel="msedge", headless=True, args=["--no-proxy-server"])
    page = browser.new_page(viewport={"width": 1600, "height": 1100}, device_scale_factor=1)
    errors = []
    page.on("pageerror", lambda e: errors.append(f"pageerror: {e}"))
    page.on("console", lambda m: errors.append(f"console.{m.type}: {m.text}") if m.type == "error" else None)
    resp = page.goto("http://127.0.0.1:8000/", wait_until="domcontentloaded", timeout=20000)
    print("status", resp.status if resp else None)
    page.wait_for_timeout(5000)
    print("title", page.title())
    for sel in ["#pillBoardText", "#pillCameraText", "#tempValue", "#netChip", "#ipChip",
                "#streamFrames", "#vFps", "#vRes", "#capCtrlText"]:
        print(sel, page.locator(sel).inner_text())
    print("usb_rows", page.locator(".usb-row").count())
    print("video_natural", page.evaluate("() => { const i=document.getElementById('videoFeed'); return [i.naturalWidth,i.naturalHeight,i.complete]; }"))
    print("errors", errors[:10])
    OUT.parent.mkdir(parents=True, exist_ok=True)
    page.screenshot(path=str(OUT), full_page=True)
    print("screenshot", OUT, OUT.stat().st_size)
    browser.close()

"""Verifica il contrasto della guida incorporata con Chromium, ChromeDriver e Selenium."""
import re
import shutil
import socket
import subprocess
import sys
import tempfile
from pathlib import Path

from selenium import webdriver
from selenium.webdriver.chrome.service import Service
from selenium.webdriver.common.by import By
from selenium.webdriver.support.ui import Select, WebDriverWait


def luminance(rgb):
    def linear(channel):
        value = channel / 255
        return value / 12.92 if value <= 0.04045 else ((value + 0.055) / 1.055) ** 2.4

    channels = [int(c) for c in re.findall(r'\d+', rgb)]
    assert len(channels) == 3, rgb
    return sum(w * linear(c) for w, c in zip((0.2126, 0.7152, 0.0722), channels))


def check_guide(driver, url):
    for theme in ('light', 'dark'):
        driver.execute_cdp_cmd('Emulation.setEmulatedMedia', {
            'features': [{'name': 'prefers-color-scheme', 'value': theme}]
        })
        driver.get(url)
        assert driver.execute_script("return matchMedia('(prefers-color-scheme: '+arguments[0]+')').matches", theme)
        find = lambda css: driver.find_element(By.CSS_SELECTOR, css)
        find('#adv-toggle').click()
        for field in ('.searchbar', '.text-query'):
            find(field + ' .query-info').click()
            assert 'scontrino & pagamento' in find('#query-guide').text
            for element in ('#query-guide', '#query-guide code', '#query-guide button'):
                colors = driver.execute_script("""
                    const style = getComputedStyle(arguments[0]);
                    return [style.color, style.backgroundColor];
                """, find(element))
                low, high = sorted(map(luminance, colors))
                ratio = (high + .05) / (low + .05)
                print(theme, field, element, round(ratio, 2))
                assert ratio >= 7, colors
            find('#query-guide button').click()


def check_picker(driver):
    def system(theme):
        driver.execute_cdp_cmd('Emulation.setEmulatedMedia', {
            'features': [{'name': 'prefers-color-scheme', 'value': theme}]
        })

    def verify(choice, expected):
        WebDriverWait(driver, 4).until(lambda browser: browser.execute_script("""
            return document.querySelector('#theme').value === arguments[0] &&
                getComputedStyle(document.documentElement).colorScheme === arguments[1];
        """, choice, expected))

    def choose(value):
        Select(driver.find_element(By.ID, 'theme')).select_by_value(value)

    verify('auto', 'dark')
    system('light')
    verify('auto', 'light')
    choose('dark')
    driver.refresh()
    verify('dark', 'dark')
    system('dark')
    choose('light')
    driver.refresh()
    verify('light', 'light')
    choose('auto')
    verify('auto', 'dark')
    system('light')
    verify('auto', 'light')
    for width in (1600, 1280, 960, 600):
        driver.set_window_size(width, 800)
        assert driver.execute_script("""
            const bar = document.querySelector('.topbar');
            const picker = document.querySelector('#theme').getBoundingClientRect();
            return bar.scrollWidth <= bar.clientWidth && picker.right <= bar.clientWidth &&
                picker.bottom <= bar.getBoundingClientRect().bottom;
        """), width
    print("Tema automatico, preferenza, ricarica e layout OK")


with tempfile.TemporaryDirectory() as tmp:
    exe = shutil.copy2(sys.argv[1], tmp)
    with socket.socket() as sock:
        sock.bind(('127.0.0.1', 0))
        port = sock.getsockname()[1]
    (Path(tmp) / 'MailArchiver.ini').write_text(f'[generale]\nporta={port}\n')
    proc = subprocess.Popen([exe, '--no-browser'], cwd=tmp, stdout=subprocess.DEVNULL)
    try:
        opts = webdriver.ChromeOptions()
        opts.binary_location = shutil.which('chromium')
        opts.add_argument('--headless')
        opts.add_argument('--disable-background-networking')
        with webdriver.Chrome(options=opts, service=Service(shutil.which('chromedriver'))) as browser:
            def ready(_):
                with socket.socket() as s:
                    return s.connect_ex(('127.0.0.1', port)) == 0
            WebDriverWait(browser, 10).until(ready)
            check_guide(browser, f'http://127.0.0.1:{port}/')
            check_picker(browser)
    finally:
        proc.terminate()
        proc.wait(timeout=10)

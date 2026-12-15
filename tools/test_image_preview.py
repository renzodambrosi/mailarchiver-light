"""Test del visualizzatore con Selenium, Chromium, chromedriver e Pillow."""
from email.message import EmailMessage
from io import BytesIO
import json
from pathlib import Path
import shutil
import socket
import subprocess
import sys
import tempfile
import time
from urllib.request import urlopen, Request
from PIL import Image
from selenium import webdriver
from selenium.webdriver.chrome.service import Service
from selenium.webdriver.common.by import By
from selenium.webdriver.support.ui import WebDriverWait


def api(path, body=None):
    payload = json.dumps(body).encode() if body is not None else None
    with urlopen(Request(base + '/api/' + path, payload, {'Content-Type':'application/json'}), timeout=5) as r:
        return json.load(r)


def sample(name, kind):
    msg = EmailMessage()
    msg['Subject'] = name
    msg['From'] = 'test@example.org'
    msg['Message-ID'] = f'<{name}@example.org>'
    if kind == 'bmp':
        msg.set_content(bmp, maintype='image', subtype='bmp')
        msg.add_header('Content-Disposition', 'attachment', filename="scontrino d'ambrosi.bmp")
    else:
        msg.set_content('   ' if kind == 'multi' else 'Corpo originale', subtype='html' if kind == 'html' else 'plain')
        msg.add_attachment(bmp, maintype='image', subtype='bmp', filename='a.bmp')
        if kind == 'multi':
            msg.add_attachment(png, maintype='image', subtype='png', filename='b.png')
    return msg.as_bytes()


def check():
    for _ in range(100):
        try:
            api('config')
            break
        except OSError:
            time.sleep(.1)
    job = api('import/path', {'root':'i','path':''})['job_id']
    for _ in range(100):
        if api(f'jobs/{job}')['status'] == 'done':
            break
        time.sleep(.1)
    rows = api('search', {})['items']
    assert len(rows) == 4, rows
    opts = webdriver.ChromeOptions()
    opts.binary_location = shutil.which('chromium')
    opts.add_argument('--headless')
    opts.add_argument('--disable-background-networking')
    with webdriver.Chrome(options=opts, service=Service(shutil.which('chromedriver'))) as driver:
        wait = WebDriverWait(driver, 8)
        for row in rows:
            kind, ident = row['subject'], row['id']
            driver.get(base)
            wait.until(lambda d:d.find_elements(By.CSS_SELECTOR, f'tr[data-id="{ident}"]'))[0].click()
            link = wait.until(lambda d:d.find_elements(By.CSS_SELECTOR, '#v-atts a'))[0]
            if kind == 'bmp':
                assert link.get_attribute('href').endswith('/parts/1')
                assert urlopen(link.get_attribute('href')).read() == bmp
            driver.switch_to.frame(driver.find_element(By.ID,'v-frame'))
            if kind in ('plain','html'):
                wait.until(lambda d:'Corpo originale' in d.find_element(By.TAG_NAME,'body').text)
                assert not driver.find_elements(By.TAG_NAME,'img')
            else:
                images = wait.until(lambda d:d.find_elements(By.TAG_NAME,'img'))
                assert len(images) == (2 if kind == 'multi' else 1)
                for image in images:
                    driver.execute_script('arguments[0].scrollIntoView()',image)
                    wait.until(lambda d:image.get_property('naturalWidth') == 602)
                    assert image.get_property('naturalHeight') == 526
            print(kind, 'OK')


with tempfile.TemporaryDirectory() as tmp:
    root = Path(tmp)
    exe = shutil.copy2(sys.argv[1],root)
    with socket.socket() as sock:
        sock.bind(('127.0.0.1',0))
        port = sock.getsockname()[1]
    base = f'http://127.0.0.1:{port}'
    (root/'MailArchiver.ini').write_text(f'[generale]\nporta={port}\n[indicizzazione]\nocr=no\n')
    (root/'importa').mkdir()
    im = Image.new('L',(602,526),128)
    b, p = BytesIO(), BytesIO()
    im.save(b,'BMP')
    im.save(p,'PNG')
    bmp, png = b.getvalue(), p.getvalue()
    for kind in ('bmp','multi','plain','html'):
        (root/'importa'/(kind+'.eml')).write_bytes(sample(kind,kind))
    proc = subprocess.Popen([exe,'--no-browser'])
    try:
        check()
    finally:
        proc.terminate()
        proc.wait(timeout=10)

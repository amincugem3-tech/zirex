# مقایسهٔ سه‌بعدی طرح‌های زریکس

[تمرین آماده برای دانلود](https://github.com/amincugem3-tech/zirex/raw/refs/tags/v0.23.0-win64.23/Zerix-design-study.zip) · [مدل‌ها و راهنمای فارسی](../../labs/fit-study/README.md) · [روش محاسبه](../../docs/fit-study.md)

![نمای بازشدهٔ طرح چهارم و مقایسهٔ شش قطر](expanded.png)

## بازخوانی مستقل مدل‌ها

با نصب Blender و از ریشهٔ مخزن، فرمان زیر را اجرا کنید. آزمون در یک فرایند تازه، هر سه فایل GLB را باز می‌کند، وجود ۹ قطعه را می‌سنجد و قطر داخلی محفظه و واشر را در مختصات جهانی می‌خواند. این آزمایش با Blender 4.3.2 اجرا شده است.

```sh
blender -b --python-exit-code 1 --python tests/fit_study_blender.py
```

## آزمون نمایشگر

برای [آزمون مرورگر](../../tests/fit_study_browser.py) به Playwright پایتون و Chromium نیاز دارید. در یک محیط مجازی با بستهٔ `playwright`، مرورگر را با `python -m playwright install chromium` نصب کنید یا مسیر نصب موجود را با `--chromium` بدهید.

```sh
python tests/fit_study_browser.py --capture comparison.png
```

این فرمان با شبکهٔ غیرفعال، انتخاب طرح، مقادیر قطر، پیوند مدل‌ها، جداسازی قطعات و بازنشانی را در پنج حالت بررسی می‌کند. مسیر تصویر باید تازه باشد. برای آزمون بستهٔ استخراج‌شده، مسیر فایل HTML را به‌عنوان آرگومان اول وارد کنید. در محیط آزمون این نسخه، باز کردن مستقیم فایل محلی در مرورگر محدود بود. با گزینهٔ `--isolated` محتوای همان HTML و JavaScript استخراج‌شده را از حافظه به مرورگر دادیم.

```sh
python tests/fit_study_browser.py Zerix/labs/fit-study/example/index.html --isolated --chromium /usr/bin/chromium
```

اجرای روزمرهٔ تمرین به ابزارهای آزمون وابسته نیست. کافی است پوشهٔ تمرین کامل استخراج شده باشد.

## کنترل هندسهٔ STEP در FreeCAD

[آزمون STEP](../../tests/fit_study_freecad.py) مدل طرح چهارم را در FreeCAD باز می‌کند، اعتبار ۹ جسم و شعاع سطح استوانه‌ای در دو جسم جدا را کنترل می‌کند. در FreeCAD 1.0.0 تعداد ۸۱ وجه و حجم کل حدود ۱۲۶٬۷۳۷٫۲۰۵ میلی‌متر مکعب ثبت شد. قطر داخلی هر دو قطعه ۲۴٫۳۱۶ میلی‌متر بود.

در لینوکس با نسخهٔ پایتون سازگار با FreeCAD، مسیر ماژول‌ها را متناسب با نصب خود تنظیم کنید.

```sh
PYTHONPATH=/usr/lib/freecad/lib /usr/bin/python3 -B tests/fit_study_freecad.py
```

[دانلود زریکس ۰٫۱۱ برای Windows 11 x64](https://github.com/amincugem3-tech/zirex/raw/refs/tags/v0.11.0-win64.11/Zerix-windows-x64.zip) · [هش فایل ZIP](https://github.com/amincugem3-tech/zirex/raw/refs/tags/v0.11.0-win64.11/Zerix-windows-x64.zip.sha256) · [فیلم ربات](https://github.com/amincugem3-tech/zirex/raw/refs/tags/v0.11.0-win64.11/Zerix-robot.mp4) · [بستهٔ نمونه و گزارش فارسی](https://github.com/amincugem3-tech/zirex/raw/refs/tags/v0.11.0-win64.11/Zerix-robot.zip)

فایل ZIP ویندوز را کامل استخراج کنید و در پوشهٔ **Zerix**، برنامهٔ **Zerix.exe** را باز کنید. راهنمای فارسی آفلاین با **Shift+F1** در دسترس است. برای نصب از لینک بالای این صفحه استفاده کنید. فایل‌های Source code در پایین صفحه فقط سورس پروژه‌اند.

## چهار محور روی یک خط زمان

از **File → SCARA robot** نمونهٔ ۱۶قطعه‌ای را باز کنید. **Ctrl+Shift+J** را بزنید و **Play** را انتخاب کنید. در ردیف ۱۳، کلید ثانیهٔ دوم را از ‎−۳۵ به ‎−۲۰ میلی‌متر تغییر دهید تا گیره در ایستگاه دوم ۱۵ میلی‌متر بالاتر بماند.

![استودیوی حرکت](https://raw.githubusercontent.com/amincugem3-tech/zirex/v0.11.0-alpha.11/docs/sequence.png)

- **Save motion…** زمان‌بندی را برای ویرایش دوباره ذخیره می‌کند. فایل `.zmotion` را کنار مونتاژ اصلی `.zasm` نگه دارید.
- **Save pose…** مونتاژ یک لحظه را ذخیره می‌کند. **Export GLB…** کل حرکت را با قطعات مستقل به یک صحنهٔ سه‌بعدی می‌برد.
- **Trace…** مسیر مبدأ یک قطعه و فاصله تا قطعهٔ دوم را در ۲ تا ۱۲۱ نمونه محاسبه می‌کند. یک نقطه از نمودار را انتخاب کنید و با **Go to sample** به همان وضعیت برگردید.
- میان‌بر گزارش جرم و اینرسی به **Ctrl+Shift+G** منتقل شد. میان‌بر **Ctrl+Shift+M** برای خروجی حرکت یک مفصل باقی ماند.

## حل حرکت از روی مختصات هدف

در [بستهٔ ربات](https://github.com/amincugem3-tech/zirex/raw/refs/tags/v0.11.0-win64.11/Zerix-robot.zip) فایل **index.html** را باز کنید. موقعیت هدف را عوض کنید، یکی از دو حالت آرنج را انتخاب کنید و فایل حرکت یا فرمان‌های عامل را بگیرید. در بستهٔ کامل همین ابزار در `labs/scara` قرار دارد. حل معکوس مخصوص ربات نمونه است.

[صحنهٔ Blender، مدل FreeCAD، هندسهٔ STEP و نقشهٔ DXF](https://github.com/amincugem3-tech/zirex/blob/v0.11.0-alpha.11/labs/scara/README.md) نیز همراه هر دو بسته هستند. برای باز کردن فایل‌های بومی این نرم‌افزارها به نصب جداگانهٔ آن‌ها نیاز دارید.

![رندر Cycles از پروژهٔ همراه](https://raw.githubusercontent.com/amincugem3-tech/zirex/v0.11.0-alpha.11/labs/scara/robot.png)

## دسترسی هوش مصنوعی

با پنج ابزار تازه، عامل محلی ۵۰ ابزار در حالت فایل و ۵۶ ابزار در جلسهٔ زنده دارد. ساخت زمان‌بندی، بازخوانی، خروجی متحرک، سنجش مسیر و ذخیرهٔ CSV از طریق MCP، پایتون و JSON در دسترس‌اند. اجرای [مثال هفت‌مرحله‌ای](https://github.com/amincugem3-tech/zirex/blob/v0.11.0-alpha.11/examples/sequence-job.json) به مدل ابری نیاز ندارد.

[راهنمای استودیوی حرکت](https://github.com/amincugem3-tech/zirex/blob/v0.11.0-alpha.11/docs/sequence.md) · [گزارش آزمون‌ها](https://github.com/amincugem3-tech/zirex/blob/v0.11.0-alpha.11/docs/validation.md) · [مدل متحرک GLB](https://github.com/amincugem3-tech/zirex/raw/refs/tags/v0.11.0-win64.11/Zerix-robot.glb)

## نمونهٔ بزرگ‌تر با شش ربات

[دانلود مونتاژ شش ایستگاه](https://github.com/amincugem3-tech/zirex/raw/refs/tags/v0.11.0-win64.11/Zerix-cell.zip) · [روش بازسازی از طریق عامل](https://github.com/amincugem3-tech/zirex/blob/v0.11.0-alpha.11/labs/workcell/README.md)

در این نمونهٔ جداگانه، ۹۶ قطعه با ۱۶ مسیر حرکت و ۱۰۲۴ کلید در یک صحنه قرار دارند. فایل `cell.zasm` را باز کنید و در استودیوی حرکت فایل `cell.zmotion` را بخوانید.

![شش ربات در زریکس](https://raw.githubusercontent.com/amincugem3-tech/zirex/v0.11.0-alpha.11/labs/workcell/cell.png)

## حدود آزمون

در Blender 4.3.2 مسیر مچ و فک راست در ۹۷ لحظه با روابط هندسی مقایسه شد. بیشترین اختلاف اندازه‌گیری‌شده برای این نمونه حدود ۰٫۰۰۱۳ میلی‌متر بود. اعتبارسنج Khronos برای این GLB خطا یا هشداری گزارش نکرد. حرکت از نوع سینماتیک مستقیم است. تحلیل نمونه‌ای ممکن است برخورد بین دو نمونه را نشان ندهد.

این نسخهٔ آزمایشی امضای دیجیتال ندارد. اجرای فایل‌های ویندوز با Wine 10 روی لینوکس بررسی شد. اجرا روی ویندوز واقعی، ورود مستقیم در Unity و Unreal و آزمون روی ربات فیزیکی هنوز انجام نشده است.

### SHA256

```text
9ec133fdf6f7172d1b4a567fa48df7fcb6cc6feb5193d0be350d795331c65d8f  Zerix-cell.zip
697401fa8fc6743b4df2b173b4eed782b0a36d37a4bba422045eb5912e6906af  Zerix-windows-x64.zip
3094d61209e2107a7e1db8b91bde8724df376419a7745e19f0b12749e881f785  Zerix-robot.zip
93ae4fa883c0c3405ff2477c49a810b040ab75a520e0489aa08b19d05a39695a  Zerix-robot.mp4
4a76148959eb1f371666ab05088d166e9d34689cdad1b94a35eba020c5d7d05f  Zerix-robot.glb
```

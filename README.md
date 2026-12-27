[دانلود زریکس ۰٫۱۰ برای ویندوز ۱۱، ۶۴ بیتی](https://github.com/amincugem3-tech/zirex/raw/refs/tags/v0.10.0-win64.10/Zerix-windows-x64.zip) · [هش SHA256](https://github.com/amincugem3-tech/zirex/raw/refs/tags/v0.10.0-win64.10/Zerix-windows-x64.zip.sha256) · [کد این نسخه](https://github.com/amincugem3-tech/zirex/tree/v0.10.0-alpha.10)

فایل ZIP را کامل استخراج کنید. در پوشهٔ **Zerix** روی **Zerix.exe** دوبار کلیک کنید. راهنمای فارسی آفلاین با **Shift+F1** باز می‌شود. برای امتحان نمونه‌ها بدون نصب برنامه، [بستهٔ کوچک ورق‌کاری و تمرین فارسی](https://github.com/amincugem3-tech/zirex/raw/refs/tags/v0.10.0-win64.10/Zerix-sheet-metal.zip) را استخراج کنید و **sheet-lab.html** را باز کنید.

## از مکانیزم تا صحنهٔ متحرک

از **File → Linear stage** میز خطی را باز کنید و **Ctrl+Shift+M** بزنید. بازوی ۰۸ یا کشویی ۰۶ را انتخاب کنید. روی خط زمان حرکت را ببینید و با **Export GLB…** کل مونتاژ را در قالب glTF 2.0 با مش‌های مستقل، رنگ‌ها و یک مسیر حرکت ذخیره کنید.

![خط زمان و حرکت لولا](https://raw.githubusercontent.com/amincugem3-tech/zirex/v0.10.0-alpha.10/docs/motion.png)

[فیلم نمونه](https://github.com/amincugem3-tech/zirex/raw/refs/tags/v0.10.0-win64.10/Zerix-hinge.mp4) · [حرکت لولا در GLB](https://github.com/amincugem3-tech/zirex/raw/refs/tags/v0.10.0-win64.10/Zerix-hinge.glb) · [حرکت کشویی در GLB](https://github.com/amincugem3-tech/zirex/raw/refs/tags/v0.10.0-win64.10/Zerix-slider.glb) · [راهنمای انتقال](https://github.com/amincugem3-tech/zirex/blob/v0.10.0-alpha.10/docs/motion.md)

برای بهینه‌سازی ترتیب مثلث‌های GLB از meshoptimizer 1.3 با مجوز MIT استفاده شده است. دو نمونه با اعتبارسنج Khronos و با بازخوانی در Blender 4.3.2 بررسی شدند. پخش مستقیم در Unity و Unreal هنوز آزموده نشده است. فیلم نمونه از فایل GLB با رندر جداگانه تهیه شده است. مسیر کشویی در انتهای حرکت تداخل عمدی دارد. برای بررسی لقی از Travel study استفاده کنید.

## ورق‌کاری و الگوی تخت

از **File → Sheet metal rail** نمونهٔ ریل را باز کنید و **Ctrl+Shift+B** بزنید. محل خم را روی مقطع یا طرح تخت انتخاب کنید، شعاع و زاویه را تغییر دهید و ابعاد ورق خام را ببینید. پیش‌نمایش سه‌بعدی، تنظیم ضریب K از روی طول نمونه، DXF لایه‌بندی‌شده، نقشهٔ چاپی SVG و جدول CSV در همین پنجره در دسترس‌اند.

![ویرایش ورق و جدول چهار خم](https://raw.githubusercontent.com/amincugem3-tech/zirex/v0.10.0-alpha.10/docs/sheet-metal.png)

برای حفظ قابلیت ویرایش از قالب **.zasm** استفاده کنید. پروژه‌های ورقی به زریکس ۰٫۱۰ یا جدیدتر نیاز دارند. نسخه‌های قدیمی فایل مونتاژ همچنان باز می‌شوند. در این نسخه ورق با عرض و ضخامت ثابت و حداکثر ۱۲ خم موازی پشتیبانی می‌شود. در DXF فقط لایهٔ **CUT** مرز برش است. برگشت فنری، دسترسی ابزار و اندازه‌های کارگاهی باید جداگانه بررسی شوند.

## اتصال به دستیار

عامل ۴۵ ابزار فایل و در مجموع ۵۱ ابزار در جلسهٔ زنده دارد. با `zerix_design` و `zerix_edit` قطعهٔ ورقی بسازید، با `zerix_unfold` و `zerix_calibrate` آن را بسنجید و با `zerix_unfold_export` الگوی تخت بگیرید. `zerix_motion` حرکت یک مفصل را همراه اجزای متصل به آن ذخیره می‌کند.

[راهنمای ورق‌کاری](https://github.com/amincugem3-tech/zirex/blob/v0.10.0-alpha.10/docs/sheet-metal.md) · [اتصال به MCP](https://github.com/amincugem3-tech/zirex/blob/v0.10.0-alpha.10/docs/ai.md) · [گزارش آزمون‌ها](https://github.com/amincugem3-tech/zirex/blob/v0.10.0-alpha.10/docs/validation.md) · [مجوزها](https://github.com/amincugem3-tech/zirex/blob/v0.10.0-alpha.10/THIRD_PARTY.md) · [منابع کتابخانه‌ها](https://github.com/amincugem3-tech/zirex/tree/v0.1.0-winlibs.1)

این نسخهٔ آزمایشی امضای دیجیتال ندارد. آزمون‌های ویندوز در Wine 10 انجام شده‌اند. اجرای بومی روی ویندوز و اتصال به سرویس تجاری هوش مصنوعی بررسی نشده‌اند.

### SHA256

```text
efc064b3fcd0ce46f3db94363c9a6c17517668e49b9d679f7e4fbffe0a7878e0  Zerix-windows-x64.zip
f197454f97668d53de97d51f8b849d70c59bc9bcc409eb122899388bc012d03f  Zerix-sheet-metal.zip
ba5076e89d1bbb0af3bd44bba7e2032afe0cbe95ad4011bd3aae5cbbc4156f99  Zerix-hinge.mp4
f071c0120b4f5c958a515047627745590ae363be24685a868663803736b5a0c4  Zerix-hinge.glb
45d36a31aaa86bde0d66f22a46fa9adfb6bea7e93aa1684a43520ce00a0126ea  Zerix-slider.glb
```

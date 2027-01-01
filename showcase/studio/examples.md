# ۱۵ نمونهٔ قابل ویرایش در زریکس

[دریافت زریکس برای ویندوز](https://github.com/amincugem3-tech/zirex/raw/refs/tags/v0.25.0-win64.25/Zerix-windows-x64.zip) · [آشنایی با محیط](README.md) · [راهنمای مونتاژ](../../docs/assembly.md)

برای شروع یک طرح جدید به نمونه نیازی ندارید. اگر می‌خواهید یکی از مدل‌های زیر را بررسی کنید، در **File → Examples** نام انگلیسی زیر تصویر را انتخاب کنید. نسخهٔ فایلی هر طرح هم در پوشهٔ `examples` همراه برنامه است. از **File → Open** می‌توانید فایل را باز کنید. پیش از تغییر یک فایل نمونه، با **Save as…** یا **Ctrl+Shift+S** آن را با نام دیگری ذخیره کنید.

تصاویر از باز کردن فایل‌های خود پروژه در نسخهٔ ۰٫۲۵ لینوکس گرفته شده‌اند. روی تصویر برای بزرگ‌نمایی یا روی نام فایل برای دیدن مشخصات طرح در گیت‌هاب کلیک کنید.

## مونتاژ و انتقال نیرو

| رولبرینگ برش‌خورده | مجموعهٔ دو چرخ‌دنده | اتصال فلنجی |
| :---: | :---: | :---: |
| [![رولبرینگ برش‌خورده](previews/bearing.png)](previews/bearing.png) | [![مجموعهٔ دو چرخ‌دنده](previews/drive.png)](previews/drive.png) | [![اتصال فلنجی](previews/flange.png)](previews/flange.png) |
| **Roller bearing** | **Twin gear drive** | **Flange coupling** |
| [`bearing.zasm`](../../examples/bearing.zasm) · ۱۴ قطعه | [`drive.zasm`](../../examples/drive.zasm) · ۱۵ قطعه | [`flange.zasm`](../../examples/flange.zasm) · ۱۵ قطعه |

## رباتیک و حرکت

| بازوی ربات اسکارا | ربات و فیکسچر | میز حرکت خطی |
| :---: | :---: | :---: |
| [![بازوی ربات اسکارا](previews/robot.png)](previews/robot.png) | [![ربات و فیکسچر](previews/fixture.png)](previews/fixture.png) | [![میز حرکت خطی](previews/stage.png)](previews/stage.png) |
| **SCARA robot** | **SCARA fixture** | **Linear stage** |
| [`robot.zasm`](../../examples/robot.zasm) · ۱۶ قطعه | [`fixture.zasm`](../../examples/fixture.zasm) · ۲۰ قطعه | [`stage.zasm`](../../examples/stage.zasm) · ۱۵ قطعه |

## آزمون تداخل و لقی

| شفت و محفظه | دو لغزنده | لغزندهٔ سریع |
| :---: | :---: | :---: |
| [![شفت و محفظه](previews/parameters.png)](previews/parameters.png) | [![دو لغزنده](previews/shuttle.png)](previews/shuttle.png) | [![لغزندهٔ سریع](previews/dash.png)](previews/dash.png) |
| **Shaft and housing** | **Twin shuttle** | **Fast slider** |
| [`parameters.zasm`](../../examples/parameters.zasm) · ۹ قطعه | [`shuttle.zasm`](../../examples/shuttle.zasm) · ۶ قطعه | [`dash.zasm`](../../examples/dash.zasm) · ۳ قطعه |

## قطعات و ساخت

| صفحهٔ ماشین‌کاری شده | براکت پارامتری | ریل ورق‌کاری |
| :---: | :---: | :---: |
| [![صفحهٔ ماشین‌کاری شده](previews/machining.png)](previews/machining.png) | [![براکت پارامتری](previews/bracket.png)](previews/bracket.png) | [![ریل ورق‌کاری](previews/sheet.png)](previews/sheet.png) |
| **Machined plate** | **Parametric bracket** | **Sheet metal rail** |
| [`machining.zasm`](../../examples/machining.zasm) · ۵ قطعه | [`bracket.zasm`](../../examples/bracket.zasm) · ۱ قطعه | [`sheet.zasm`](../../examples/sheet.zasm) · ۱ قطعه |

## پروفیل و سطوح

| مبدل کانال | بدنهٔ حسگر | بوش عبور کابل |
| :---: | :---: | :---: |
| [![مبدل کانال](previews/duct.png)](previews/duct.png) | [![بدنهٔ حسگر](previews/housing.png)](previews/housing.png) | [![بوش عبور کابل](previews/mold.png)](previews/mold.png) |
| **Transition duct** | **Sensor housing** | **Panel grommet** |
| [`duct.zasm`](../../examples/duct.zasm) · ۱۷ قطعه | [`housing.zasm`](../../examples/housing.zasm) · ۱ قطعه | [`mold.zasm`](../../examples/mold.zasm) · ۱ قطعه |

برای آزمودن حرکت، **SCARA robot** را باز کنید و **Ctrl+3** را بزنید. برای مقایسهٔ لقی، **Shaft and housing** را باز کنید و [تمرین شش طرح](../../docs/fit-study.md) را دنبال کنید. برای بازگشت به یک مونتاژ خالی **Ctrl+N** را بزنید.

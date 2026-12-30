## زریکس ۰٫۲۰ برای Windows 11 x64

[دانلود زریکس برای ویندوز](https://github.com/amincugem3-tech/zirex/raw/refs/tags/v0.20.0-win64.20/Zerix-windows-x64.zip) · [تمرین فارسی و مدل‌ها](https://github.com/amincugem3-tech/zirex/raw/refs/tags/v0.20.0-win64.20/Zerix-delta-study.zip) · [راهنمای مقایسه](https://github.com/amincugem3-tech/zirex/blob/v0.20.0-alpha.20/docs/delta.md)

![مقایسهٔ صفحهٔ یاتاقان در زریکس](https://raw.githubusercontent.com/amincugem3-tech/zirex/v0.20.0-alpha.20/docs/delta.png)

### پیدا کردن تفاوت دو نسخهٔ قطعه

ZIP ویندوز را کامل استخراج کنید و در پوشهٔ Zerix فایل **Zerix.exe** را اجرا کنید. در همان پوشه **START.html** راهنمای فارسی آفلاین است.

۱. مدل `labs/delta/example/after.zasm` را باز کنید و **Ctrl+Alt+R** بزنید.
۲. از **Open reference…** فایل `before.zasm` یا `before.step` را از همان پوشه باز کنید.
۳. با **Changes only** قسمت‌های افزوده را به رنگ سبز و قسمت‌های حذف‌شده را به رنگ قرمز ببینید. تلرانس را روی ۰٫۱ میلی‌متر تنظیم کنید و **Outside only** را بزنید.
۴. سطر سوراخ نصب با جابه‌جایی محور ۳ میلی‌متر را انتخاب کنید. در **Before** و **After** تغییر قطر از ۱۶ به ۱۲ میلی‌متر و جابه‌جایی سوراخ را بررسی کنید.

در این تمرین ۷ جفت از ۲۵ جفت وجه بیرون تلرانس‌اند. حجم افزوده ۶٬۵۲۸٫۷۳ و حجم حذف‌شده ۸٬۱۶۴٫۴۱ میلی‌متر مکعب است. اگرچه حجم خالص فقط ۱٬۶۳۵٫۶۸ میلی‌متر مکعب کاهش یافته، در مجموع ۱۴٬۶۹۳٫۱۴ میلی‌متر مکعب تغییر کرده است. مدل‌های بومی و STEP همین نتیجه را دادند.

از **Export…** یک [برگهٔ PNG](https://raw.githubusercontent.com/amincugem3-tech/zirex/v0.20.0-alpha.20/docs/delta-sheet.png)، گزارش JSON، جدول CSV یا صحنهٔ GLB بگیرید. برای GLB نام فایل تازه انتخاب کنید. برای STEP ابتدا یکی از سه ناحیهٔ **Added**، **Removed** یا **Common** را نمایش دهید.

### نمایش متحرک همان مدل

![نمای تفکیک‌شده در Blender](https://raw.githubusercontent.com/amincugem3-tech/zirex/v0.20.0-alpha.20/showcase/revisions/Zerix-revisions.png)

[مدل متحرک پنج‌ثانیه‌ای GLB](https://github.com/amincugem3-tech/zirex/raw/refs/tags/v0.20.0-alpha.20/showcase/revisions/Zerix-revisions.glb) · [صحنهٔ قابل‌ویرایش Blender](https://github.com/amincugem3-tech/zirex/raw/refs/tags/v0.20.0-alpha.20/showcase/revisions/Zerix-revisions.blend) · [روش ساخت با پایتون](https://github.com/amincugem3-tech/zirex/blob/v0.20.0-alpha.20/showcase/revisions/README.md)

این دو فایل جداگانه از خروجی زریکس ساخته شده‌اند. جابه‌جایی نمایشی قسمت‌ها برای دیدن تفاوت‌هاست. بررسی ابعاد را روی قطعهٔ اصلی انجام دهید. فایل GLB متحرک و صحنهٔ Blender با بازخوانی در Blender 4.3.2 آزمایش شدند. برای خود زریکس به نصب Blender نیازی ندارید.

### دستیار هوش مصنوعی

با `zerix_delta` دو فایل را مقایسه کنید. `zerix_delta_export` گزارش یا هندسهٔ تغییرات را ذخیره می‌کند و امکان کنترل نسخهٔ هر دو ورودی را دارد. `zerix_live_delta` دو قطعه را در مونتاژ باز بررسی می‌کند. در نمونهٔ **Linear stage** ریل‌های ۲ و ۳ در مختصات محلی یکسان‌اند اما در محل نصب خود هیچ حجم مشترکی ندارند.

[نمونهٔ قابل اجرا](https://github.com/amincugem3-tech/zirex/blob/v0.20.0-alpha.20/examples/delta-job.json) · [جلسهٔ زنده](https://github.com/amincugem3-tech/zirex/blob/v0.20.0-alpha.20/docs/live.md) · [کولیس و تلرانس](https://github.com/amincugem3-tech/zirex/blob/v0.20.0-alpha.20/docs/caliper.md) · [روش آزمون](https://github.com/amincugem3-tech/zirex/blob/v0.20.0-alpha.20/docs/validation.md)

### دامنهٔ بررسی و محدودیت‌ها

- در هر طرف یک جسم بسته انتخاب کنید. حجم‌ها روی هندسهٔ CAD محاسبه می‌شوند. تطبیق ابعاد تخمینی است و فقط صفحه‌ها و استوانه‌های قابل تطبیق را پوشش می‌دهد. سطوح بدون جفت را جداگانه بررسی کنید. هم‌راستاسازی خودکار انجام نمی‌شود.
- ۵۷ آزمون CTest و ۱۷ آزمون زندهٔ MCP روی لینوکس موفق بودند. بستهٔ استخراج‌شدهٔ ویندوز، مسیرهای شروع و رد کردن موشن، خروجی‌های STEP و GLB و ۸ آزمون زنده در Wine 10 بررسی شدند. این نسخهٔ آزمایشی امضای دیجیتال ندارد و هنوز روی ویندوز واقعی آزمایش نشده است.
- کد برنامه در برچسب انتشار قرار دارد. بستهٔ ویندوز و تمرین در برچسب دانلود جداگانه نگهداری می‌شوند.

### SHA-256

```text
f860b55512ee680951f78e046f32409180a53d96168dd16c2cb25acb655f0bf8  Zerix-windows-x64.zip
3b0155a1916a223f2b223050869b93635a91e11a1b93481bc8af6a602f993b7b  Zerix-delta-study.zip
```

## زریکس ۰٫۱۸ برای Windows 11 x64

[دانلود برنامهٔ ویندوز](https://github.com/amincugem3-tech/zirex/raw/refs/tags/v0.18.0-win64.18/Zerix-windows-x64.zip) · [دریافت تمرین تعاملی با مدل‌های STEP و GLB](https://github.com/amincugem3-tech/zirex/raw/refs/tags/v0.18.0-win64.18/Zerix-housing-study.zip) · [راهنمای فارسی](https://github.com/amincugem3-tech/zirex/blob/v0.18.0-alpha.18/docs/wall.md)

![اندازه‌گیری دیوارهٔ محفظهٔ حسگر در زریکس](https://raw.githubusercontent.com/amincugem3-tech/zirex/v0.18.0-alpha.18/docs/wall.png)

### پیدا کردن دیوارهٔ نازک

فایل ZIP را کامل استخراج کنید و در پوشهٔ Zerix روی **Zerix.exe** بزنید. از **File → Sensor housing** محفظهٔ حسگر را باز کنید و **Ctrl+Alt+W** را بزنید. با حدهای ۳ و ۷ میلی‌متر، نوار قرمز وسط بدنه را انتخاب کنید. زریکس کوتاه‌ترین مسیر اندازه‌گیری‌شده روی آن وجه را نشان می‌دهد. در نمونهٔ اولیه این مسیر از وجه ۱۲ تا وجه ۲۴ حدود ۲ میلی‌متر است.

- با انتخاب مقطع، داخل قطعه را ببینید. با تغییر حد بالا و پایین، همان اندازه‌گیری‌ها دوباره دسته‌بندی می‌شوند.
- با **Export…** یک [برگهٔ تصویری همراه با مقطع](https://raw.githubusercontent.com/amincugem3-tech/zirex/v0.18.0-alpha.18/docs/wall-sheet.png) یا گزارش هر وجه به‌صورت CSV و JSON بگیرید.

### مقایسهٔ چند طرح

در **Compare sizes…** برای یک پارامتر مستقل تا ۹ اندازه را مقایسه کنید. پس از بررسی نتایج، **Apply size** اندازهٔ انتخابی را روی مدل اعمال می‌کند. در پنجرهٔ مونتاژ با **Ctrl+Z** می‌توانید به طرح قبلی برگردید.

![مقایسهٔ ضخامت و جرم چهار طرح](https://raw.githubusercontent.com/amincugem3-tech/zirex/v0.18.0-alpha.18/docs/wall-sizes.png)

بین چهار ضخامت ۲، ۳، ۳٫۵ و ۴ میلی‌متری، ۳٫۵ میلی‌متر سبک‌ترین گزینه‌ای بود که نمونه‌ای زیر ۳ میلی‌متر نداشت. جرم محفظه حدود ۱۴٫۶۴ گرم بیشتر شد. سهم سطح نازک از ۲۲٫۷۴٪ به صفر رسید و حدود ۵٫۴٪ از سطح همچنان نیاز به بررسی دارد.

برای دیدن مقطع تعاملی و باز کردن هر دو مدل در نرم‌افزارهای دیگر، فایل `labs/housing/example/index.html` را در مرورگر باز کنید. اگر فقط تمرین را دانلود کردید، `index.html` را پس از استخراج باز کنید. این تمرین آفلاین است. [دستور بازسازی تمرین با خط فرمان و پایتون](https://github.com/amincugem3-tech/zirex/blob/v0.18.0-alpha.18/labs/housing/README.md)

### ابزارهای هوش مصنوعی

چهار ابزار به زریکس اضافه شده است. `zerix_wall` ضخامت را روی فایل می‌سنجد، `zerix_wall_variants` اندازه‌ها را بدون تغییر فایل اصلی مقایسه می‌کند و `zerix_wall_export` گزارش می‌سازد. در جلسهٔ زنده، `zerix_live_wall` روی نسخهٔ فعلی مونتاژ، شمارهٔ وجه و دو سر مسیر را برمی‌گرداند و به درخواست دستیار برگهٔ PNG می‌دهد. [نمونهٔ اجرای دسته‌ای](https://github.com/amincugem3-tech/zirex/blob/v0.18.0-alpha.18/examples/wall-job.json) · [اتصال زنده با MCP](https://github.com/amincugem3-tech/zirex/blob/v0.18.0-alpha.18/docs/live.md#wall)

### دقت و وضعیت انتشار

این تحلیل با نمونه‌برداری از سطح مثلث‌بندی‌شدهٔ یک قطعه انجام می‌شود. در مدل ۳ میلی‌متری، کمترین نمونه حدود ۲٫۹۹۸ میلی‌متر به دست آمد. جزئیات کوچک ممکن است از قلم بیفتند و بعضی مسیرها از بخش توپر بگذرند. پیش از ساخت، نواحی نامشخص، مقاطع حساس و تلرانس‌ها را جداگانه بررسی کنید.

این نسخهٔ آزمایشی امضای دیجیتال ندارد. آزمون‌های بومی روی لینوکس و بررسی بستهٔ ویندوز زیر Wine 10 انجام شد. اجرای مستقیم روی Windows 11 هنوز بررسی نشده است. [جزئیات آزمون‌ها](https://github.com/amincugem3-tech/zirex/blob/v0.18.0-alpha.18/docs/validation.md)

برای کنترل فایل ویندوز در PowerShell، خروجی `Get-FileHash .\Zerix-windows-x64.zip -Algorithm SHA256` را با مقدار زیر مقایسه کنید.

```text
78206a5e8b7fbba89bc6f841879ab2960caff18d0bb28e35becd09d04de761c6  Zerix-windows-x64.zip
a20087fd6b2b44740acd24f9f7e951e97cf8cb03f1ea3fecfa4698d74063c85e  Zerix-housing-study.zip
```

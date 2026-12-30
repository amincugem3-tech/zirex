# نمایش متحرک تغییرات صفحهٔ یاتاقان

[فایل متحرک GLB](https://github.com/amincugem3-tech/zirex/raw/refs/tags/v0.20.0-alpha.20/showcase/revisions/Zerix-revisions.glb) · [صحنهٔ Blender](https://github.com/amincugem3-tech/zirex/raw/refs/tags/v0.20.0-alpha.20/showcase/revisions/Zerix-revisions.blend) · [مقایسه در زریکس](../../docs/delta.md)

![نمای تفکیک‌شدهٔ مادهٔ افزوده و حذف‌شده](Zerix-revisions.png)

این صحنه از [خروجی GLB زریکس](../../labs/delta/example/changes.glb) ساخته شده و به فایل بیرونی نیاز ندارد. در Blender 4.3.2 صحنهٔ `Zerix-revisions.blend` را باز کنید و برای پخش حرکت **Space** را بزنید. فریم ۱ محل واقعی نواحی و فریم ۶۱ نمای تفکیک‌شده را نشان می‌دهد. برای رندر فریم جاری **F12** را بزنید.

در چرخهٔ پنج‌ثانیه‌ای، قسمت سبز ۲۴ میلی‌متر و قسمت قرمز ۳۳ میلی‌متر بالاتر می‌آیند و دوباره به جای خود برمی‌گردند. این جابه‌جایی‌ها فقط برای نمایش اختلاف دو طرح انتخاب شده‌اند. برای بررسی هندسهٔ واقعی از مدل‌های [قبل](../../labs/delta/example/before.step) و [بعد](../../labs/delta/example/after.step) و برای اندازه‌ها از [گزارش زریکس](../../labs/delta/example/delta.json) استفاده کنید.

## ساخت نمونه با مدل خودتان

در زریکس دو مدل را با **Ctrl+Alt+R** مقایسه کنید و با **Export… → Full scene** صحنهٔ کامل را در قالب GLB بگیرید. اگر هر سه ناحیهٔ افزوده، حذف‌شده و مشترک وجود داشته باشند، با پایتون ۳ و بدون نصب کتابخانهٔ جانبی می‌توانید حرکت را به فایل اضافه کنید. از ریشهٔ مخزن این دستور را با نام‌های فایل خودتان اجرا کنید.

```sh
python showcase/revisions/animate.py changes.glb motion.glb --added-mm 24 --removed-mm 33
```

این اسکریپت داده‌های اصلی مش و متریال را حفظ می‌کند. در فایل خروجی دو مسیر حرکت برای گره‌های `added` و `removed` ثبت می‌شود. در پخش‌کنندهٔ سازگار با انیمیشن glTF، کلیپ **Zerix - material changes** را انتخاب کنید.

برای بازسازی نمونهٔ یاتاقان با دوربین، نور، پرداخت لبه و متریال فلزی، Blender 4.3.2 را در حالت پس‌زمینه اجرا کنید. فایل‌هایی با نام خروجی نباید از قبل در پوشهٔ مقصد باشند. قاب دوربین مخصوص ابعاد همین مدل تنظیم شده است.

```sh
mkdir reel
blender --background --factory-startup --python-exit-code 1 --python showcase/revisions/zerix_studio.py -- labs/delta/example/changes.glb reel
```

فایل‌های نمایشی جدا از بستهٔ ویندوز منتشر می‌شوند. در زریکس برای مقایسه و تولید خروجی اصلی به نصب Blender نیازی ندارید.

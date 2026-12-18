# دریافت جداگانهٔ ۳۴ سورس منتخب

از ستون آخر، آرشیو همان پروژه را مستقیماً از مخزن زیرکس دریافت کنید. حجم‌ها برحسب MiB هستند. نام هر پروژه به کامیت اصلی آن می‌رسد. ستون کاربرد نشان می‌دهد این ابزار چه کمکی به توسعه می‌تواند بکند. [قابلیت‌های فعلی زیرکس](../README.md) و [جدول آزمون‌ها](../docs/validation.md) جداگانه ثبت شده‌اند.

[هش‌های SHA-256](https://github.com/amincugem3-tech/zirex/blob/v0.1.0-sources.1/SHA256SUMS.txt) · [شواهد مجوز ۲۹۶ مرجع](catalog.md) · [شرایط و محدودیت‌های آرشیو](README.md) · [سورس وابستگی‌های ویندوز](https://github.com/amincugem3-tech/zirex/tree/v0.1.0-winlibs.1)

فایل‌های از پیش ساختهٔ wheels و داده‌های test_data در آرشیو Fabex کنار گذاشته شده‌اند. برای MaterialX هر سه بخش را بگیرید و به ترتیب شماره به هم متصل کنید. زیرماژول‌های داخلی و فایل‌های بزرگ Git LFS ممکن است به دریافت جداگانه نیاز داشته باشند.

## مدل‌سازی، طراحی قطعه و اسکچ

| پروژه | کاربرد پیشنهادی | حجم | دانلود سورس |
|---|---|---:|---|
| [blender](https://github.com/blender/blender/tree/ec6e62d40fa9e9d1bea33ad5d00148c99a4f0832) | مرجع تعامل در نمای سه‌بعدی، درخت صحنه و تاریخچه | 74.36 | [دریافت](https://github.com/amincugem3-tech/zirex/raw/refs/tags/v0.1.0-sources.1/blender-ec6e62d40fa9.tar.gz) |
| [occt](https://github.com/Open-Cascade-SAS/OCCT/tree/a016080bf6738d6aeae020badee4e888ad1540a5) | هندسهٔ دقیق مرزی، سطوح، گردکردن لبه، برش و STEP | 46.30 | [دریافت](https://github.com/amincugem3-tech/zirex/raw/refs/tags/v0.1.0-sources.1/occt-a016080bf673.tar.gz) |
| [freecad](https://github.com/FreeCAD/FreeCAD/tree/b3859be719d1b332cc0da58bc7a9f90cf8a4ff60) | مرجع طراحی قطعه، مونتاژ، نقشهٔ ساخت، تحلیل و CAM | 74.94 | [دریافت](https://github.com/amincugem3-tech/zirex/raw/refs/tags/v0.1.0-sources.1/freecad-b3859be719d1.tar.gz) |
| [openscad](https://github.com/openscad/openscad/tree/bd45a510d17b4e9ea9598e0217e0420011f81b2a) | تولید خانوادهٔ قطعات با اسکریپت و عملیات حجمی | 24.63 | [دریافت](https://github.com/amincugem3-tech/zirex/raw/refs/tags/v0.1.0-sources.1/openscad-bd45a510d17b.tar.gz) |
| [cad-sketcher](https://github.com/hlorus/CAD_Sketcher/tree/6cba5414f20b0f9852edc645fe12bd954d09425a) | رسم با قید طول، زاویه، مماس و هم‌مرکزی | 21.46 | [دریافت](https://github.com/amincugem3-tech/zirex/raw/refs/tags/v0.1.0-sources.1/cad-sketcher-6cba5414f20b.tar.gz) |
| [solvespace](https://github.com/solvespace/solvespace/tree/5c190bb5d5b36b7ac27fc6ea95c3cbc1b8b6f45c) | اسکچ مقید، قطعهٔ سه‌بعدی و سازوکارهای متحرک | 3.58 | [دریافت](https://github.com/amincugem3-tech/zirex/raw/refs/tags/v0.1.0-sources.1/solvespace-5c190bb5d5b3.tar.gz) |
| [cadquery](https://github.com/CadQuery/cadquery/tree/037c089c891b346ef7522dafad7cbea5d933f960) | ساخت قطعه و مونتاژ با پایتون روی OCCT و خروجی STEP و DXF | 7.60 | [دریافت](https://github.com/amincugem3-tech/zirex/raw/refs/tags/v0.1.0-sources.1/cadquery-037c089c891b.tar.gz) |
| [build123d](https://github.com/build123d/build123d/tree/1b696a95e791140e7546b49b4eb3717601f9bca3) | گزینهٔ جایگزین CadQuery برای قطعات پارامتریک و نقشه | 25.07 | [دریافت](https://github.com/amincugem3-tech/zirex/raw/refs/tags/v0.1.0-sources.1/build123d-1b696a95e791.tar.gz) |
| [ceres-solver](https://github.com/ceres-solver/ceres-solver/tree/7a28e0ba6188dbcf8624b1bb7b38402fd2b09e52) | حل عددی قیود سفارشی با کمینه‌کردن خطا | 3.29 | [دریافت](https://github.com/amincugem3-tech/zirex/raw/refs/tags/v0.1.0-sources.1/ceres-solver-7a28e0ba6188.tar.gz) |
| [nurbs-python](https://github.com/orbingol/NURBS-Python/tree/2d19713a5e097ae99fda38b02b9b35d58c2aeb13) | ساخت و ارزیابی منحنی و سطح NURBS برای بدنهٔ محصول | 3.28 | [دریافت](https://github.com/amincugem3-tech/zirex/raw/refs/tags/v0.1.0-sources.1/nurbs-python-2d19713a5e09.tar.gz) |

## مونتاژ، ورق‌کاری و تجهیزات مکانیکی

| پروژه | کاربرد پیشنهادی | حجم | دانلود سورس |
|---|---|---:|---|
| [a2plus](https://github.com/kbwbe/A2plus/tree/62496b102224dc469d8fda3c4c1146baaf760efd) | جای‌گذاری و مقیدکردن قطعات در یک مونتاژ | 1.90 | [دریافت](https://github.com/amincugem3-tech/zirex/raw/refs/tags/v0.1.0-sources.1/a2plus-62496b102224.tar.gz) |
| [ondsel-solver](https://github.com/FreeCAD/OndselSolver/tree/4be80eef02a3486cda0d78f3ccbb308d207a9639) | حل قیود مونتاژ و حرکت چندجسمی، شاخهٔ FreeCAD | 4.47 | [دریافت](https://github.com/amincugem3-tech/zirex/raw/refs/tags/v0.1.0-sources.1/ondsel-solver-4be80eef02a3.tar.gz) |
| [fasteners](https://github.com/shaise/FreeCAD_FastenersWB/tree/f11965c1b800790f458609f241ebba6f61848827) | انتخاب و جای‌گذاری پیچ و مهرهٔ استاندارد | 1.29 | [دریافت](https://github.com/amincugem3-tech/zirex/raw/refs/tags/v0.1.0-sources.1/fasteners-f11965c1b800.tar.gz) |
| [gears](https://github.com/looooo/freecad.gears/tree/1c2704284f38fc7e72dcc0504546e52467627f66) | تولید چرخ‌دنده با تعداد دندانه و مدول دلخواه | 17.55 | [دریافت](https://github.com/amincugem3-tech/zirex/raw/refs/tags/v0.1.0-sources.1/gears-1c2704284f38.tar.gz) |
| [sheetmetal](https://github.com/shaise/FreeCAD_SheetMetal/tree/fdb37c35780a9544238ad12448953fc1098a48d7) | خم‌کاری و ساخت گستردهٔ ورق پیش از برش | 1.19 | [دریافت](https://github.com/amincugem3-tech/zirex/raw/refs/tags/v0.1.0-sources.1/sheetmetal-fdb37c35780a.tar.gz) |

## ساخت، ماشین‌کاری و چیدمان

| پروژه | کاربرد پیشنهادی | حجم | دانلود سورس |
|---|---|---:|---|
| [fabex](https://github.com/vilemduha/blendercam/tree/831dd8954601d2a427e0d0db04e11defcd3fe124) | ساخت مسیر ابزار CNC و شبیه‌سازی برداشت ماده | 18.41 | [دریافت](https://github.com/amincugem3-tech/zirex/raw/refs/tags/v0.1.0-sources.1/fabex-831dd8954601.tar.gz) |
| [opencamlib](https://github.com/aewallin/opencamlib/tree/1a450b7c3d3b669224a2a5d09aab7f319794574c) | محاسبهٔ مسیر فرز روی سطوح سه‌بعدی | 6.18 | [دریافت](https://github.com/amincugem3-tech/zirex/raw/refs/tags/v0.1.0-sources.1/opencamlib-1a450b7c3d3b.tar.gz) |
| [gcode-parser](https://github.com/cncjs/gcode-parser/tree/0df4f3dce3f9a27a5293828f741736e0e88ec0e5) | خواندن فرمان‌های G-code برای بازبینی فایل | 0.08 | [دریافت](https://github.com/amincugem3-tech/zirex/raw/refs/tags/v0.1.0-sources.1/gcode-parser-0df4f3dce3f9.tar.gz) |
| [gcode-toolpath](https://github.com/cncjs/gcode-toolpath/tree/1dc75a188c0e56f3a7732614b6801ce231654830) | تبدیل فرمان‌ها به هندسهٔ مسیر برای نمایش | 0.08 | [دریافت](https://github.com/amincugem3-tech/zirex/raw/refs/tags/v0.1.0-sources.1/gcode-toolpath-1dc75a188c0e.tar.gz) |
| [libnest2d](https://github.com/tamasmeszaros/libnest2d/tree/663daa69e1d7478669f714218e27681edbc96640) | جای‌گذاری شکل‌های نامنظم کنار هم | 0.34 | [دریافت](https://github.com/amincugem3-tech/zirex/raw/refs/tags/v0.1.0-sources.1/libnest2d-663daa69e1d7.tar.gz) |
| [packingsolver](https://github.com/fontanf/packingsolver/tree/34e4179086cd945d583679f98c9aa30a7d7b43e0) | چیدمان با محدودیت ابعاد ورق و کاهش پرت | 28.86 | [دریافت](https://github.com/amincugem3-tech/zirex/raw/refs/tags/v0.1.0-sources.1/packingsolver-34e4179086cd.tar.gz) |

## مش، نقشه، تبادل فایل و اسکن

| پروژه | کاربرد پیشنهادی | حجم | دانلود سورس |
|---|---|---:|---|
| [ezdxf](https://github.com/mozman/ezdxf/tree/aa64a27b38efce32af0a696d817efce61eb3e516) | خواندن و نوشتن DXF برای نقشه، برش و لایه‌بندی | 43.15 | [دریافت](https://github.com/amincugem3-tech/zirex/raw/refs/tags/v0.1.0-sources.1/ezdxf-aa64a27b38ef.tar.gz) |
| [tinygltf](https://github.com/syoyo/tinygltf/tree/1a86212a13e5e863d7ce72f88c3dc2987351c492) | خواننده و نویسندهٔ سبک glTF برای C++ | 7.23 | [دریافت](https://github.com/amincugem3-tech/zirex/raw/refs/tags/v0.1.0-sources.1/tinygltf-1a86212a13e5.tar.gz) |
| [lib3mf](https://github.com/3MFConsortium/lib3mf/tree/bfb5df00057fae7e306c511fa7c6ff476dfaad28) | خروجی چاپ سه‌بعدی با واحد، رنگ و چند قطعه | 37.25 | [دریافت](https://github.com/amincugem3-tech/zirex/raw/refs/tags/v0.1.0-sources.1/lib3mf-bfb5df00057f.tar.gz) |
| [manifold](https://github.com/elalish/manifold/tree/39b24b7c0bc4f6148f0aeca2e81f1d5cf9dbe29c) | اتحاد، تفاضل و تقاطع مش‌های حجمی بسته | 38.58 | [دریافت](https://github.com/amincugem3-tech/zirex/raw/refs/tags/v0.1.0-sources.1/manifold-39b24b7c0bc4.tar.gz) |
| [meshio](https://github.com/nschloe/meshio/tree/b2ee99842e119901349fdeee06b5bf61e01f450a) | تبدیل قالب‌های مش و دادهٔ عددی بین حل‌گرها | 0.15 | [دریافت](https://github.com/amincugem3-tech/zirex/raw/refs/tags/v0.1.0-sources.1/meshio-b2ee99842e11.tar.gz) |
| [open3d](https://github.com/isl-org/Open3D/tree/d40a92d1f0631093bb624a79da2f56242b1be72b) | هم‌ترازی اسکن، فیلتر نقاط و بازسازی سطح | 50.22 | [دریافت](https://github.com/amincugem3-tech/zirex/raw/refs/tags/v0.1.0-sources.1/open3d-d40a92d1f063.tar.gz) |
| [trimesh](https://github.com/mikedh/trimesh/tree/b185452cfbb1059bb17349df0f5f41c30d44d582) | حجم، مرکز جرم، مقطع و بررسی بسته‌بودن مش در پایتون | 13.13 | [دریافت](https://github.com/amincugem3-tech/zirex/raw/refs/tags/v0.1.0-sources.1/trimesh-b185452cfbb1.tar.gz) |
| [measureit-arch](https://github.com/kevancress/MeasureIt_ARCH/tree/a7d649ed5eae29ac3fb6bbc5e8384eb9956e04bb) | ابعاد، حاشیه‌نویسی و خروجی نقشهٔ برداری یا DXF | 7.98 | [دریافت](https://github.com/amincugem3-tech/zirex/raw/refs/tags/v0.1.0-sources.1/measureit-arch-a7d649ed5eae.tar.gz) |

## گره‌ها، مواد و نقاشی دیجیتال

| پروژه | کاربرد پیشنهادی | حجم | دانلود سورس |
|---|---|---:|---|
| [sverchok](https://github.com/nortikin/sverchok/tree/7bcbb77c284e2f24acc87228551f0ec177dea34a) | ساخت الگو، پوسته و فرم پارامتریک با گره‌ها | 17.72 | [دریافت](https://github.com/amincugem3-tech/zirex/raw/refs/tags/v0.1.0-sources.1/sverchok-7bcbb77c284e.tar.gz) |
| [materialx](https://github.com/AcademySoftwareFoundation/MaterialX/tree/0cea7c652bf29b85401724e179c798a15dfa7389) | تعریف قابل انتقال شبکهٔ متریال بین برنامه‌ها | 109.79 | [1](https://github.com/amincugem3-tech/zirex/raw/refs/tags/v0.1.0-sources.1/materialx-0cea7c652bf2.tar.gz.part000) · [2](https://github.com/amincugem3-tech/zirex/raw/refs/tags/v0.1.0-sources.1/materialx-0cea7c652bf2.tar.gz.part001) · [3](https://github.com/amincugem3-tech/zirex/raw/refs/tags/v0.1.0-sources.1/materialx-0cea7c652bf2.tar.gz.part002) |
| [openpbr](https://github.com/AcademySoftwareFoundation/OpenPBR/tree/51b14a8afa42441881254d22a5fe807a95f35591) | مرجع پارامترهای سطح فیزیکی برای هماهنگ‌کردن شیدرها | 59.60 | [دریافت](https://github.com/amincugem3-tech/zirex/raw/refs/tags/v0.1.0-sources.1/openpbr-51b14a8afa42.tar.gz) |
| [libmypaint](https://github.com/mypaint/libmypaint/tree/d5a88fbe6649d5ec776bc42ec8c1f4bb29d7fd7f) | موتور قلم حساس به فشار برای طراحی مفهومی | 1.26 | [دریافت](https://github.com/amincugem3-tech/zirex/raw/refs/tags/v0.1.0-sources.1/libmypaint-d5a88fbe6649.tar.gz) |
| [ucupaint](https://github.com/ucupumar/ucupaint/tree/cc8ed81552f1b69de4f21ff35d88c5af61518436) | نقاشی چندلایه با ماسک و کانال‌های متریال در Cycles و Eevee | 1.95 | [دریافت](https://github.com/amincugem3-tech/zirex/raw/refs/tags/v0.1.0-sources.1/ucupaint-cc8ed81552f1.tar.gz) |

## اتصال سه بخش MaterialX در ویندوز

در پوشهٔ دانلود، Command Prompt را باز کنید و این فرمان‌ها را اجرا کنید. مقدار نهایی را با هش ثبت‌شده مقایسه کنید.

```bat
copy /b materialx-0cea7c652bf2.tar.gz.part000+materialx-0cea7c652bf2.tar.gz.part001+materialx-0cea7c652bf2.tar.gz.part002 materialx-0cea7c652bf2.tar.gz
certutil -hashfile materialx-0cea7c652bf2.tar.gz SHA256
```

هش نهایی MaterialX برابر با `8bca6eaa054390b0e85ed03e42bb1e239980ce843d3fa91a9faa6d14d2bc6b52` است.

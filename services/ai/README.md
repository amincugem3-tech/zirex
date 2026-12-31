# اتصال مدل‌های هوش مصنوعی به زریکس از پایتون

[رابط پایتون](zerix_ai.py) فهرست ابزارها و مشخصات ورودی هر ابزار را از فایل اجرایی `zerix-agent` می‌گیرد. مدل‌سازی و دریافت خروجی با زریکس روی دستگاه خودتان انجام می‌شود. برای اجرای [نمونه](demo.py) فقط زریکس و پایتون ۳٫۹ یا جدیدتر لازم دارید. نمونه به کلید API، نصب بسته‌های پایتون یا اتصال اینترنت نیاز ندارد.

## اجرای نمونهٔ شش‌قطعه‌ای

از پوشهٔ استخراج‌شدهٔ زریکس در PowerShell اجرا کنید. در این مثال پوشهٔ پروژه در Documents ساخته می‌شود.

```powershell
$work = Join-Path ([Environment]::GetFolderPath("MyDocuments")) "Zerix Demo"
New-Item -ItemType Directory -Force -Path $work | Out-Null
py -3 -B .\services\ai\demo.py "$work"
```

زریکس یک پایه، فلنج، بوش، محور پله‌دار و دو پیچ می‌سازد. سپس فاصلهٔ بوش و محور را کنترل می‌کند و جرم مجموعه را به دست می‌آورد. لقی شعاعی باید حدود **۰٫۱ میلی‌متر** و جرم با چگالی‌های نمونه حدود **۳۷۵٫۳۸۸ گرم** باشد.

در پوشهٔ پروژه فایل مونتاژ قابل ویرایش `.zasm`، هندسهٔ دقیق `.step`، مدل رنگی `.glb` و تصویر اندازه‌گذاری‌شدهٔ `.png` را می‌بینید. پیشوند نام فایل‌ها در هر اجرا تازه است. نمونه پیش از هر محاسبه و تبدیل با `expectedSha256` بررسی می‌کند که مدل اولیه عوض نشده باشد.

برای ساخت تصویر استودیویی هم می‌توانید مسیر نصب مطمئن بلندر را مشخص کنید. در صورت اجرای نمونه از مخزن سورس، مسیر برنامهٔ نصب‌شده را نیز با `--agent` بدهید.

```powershell
py -3 -B .\services\ai\demo.py "$work" --agent "C:\CAD\Zerix\zerix-agent.exe" --blender "C:\Apps\Blender\blender.exe"
```

## کار با مونتاژ باز در زریکس

[نمونهٔ اتصال زنده](live_demo.py) با پنجرهٔ باز زریکس کار می‌کند. ابتدا در **File → Linear stage** میز خطی را باز کنید. **Ctrl+Shift+L** یا **AI → Live session…** را بزنید. با **Choose folder…** همان پوشهٔ `$work` را انتخاب کنید. در **Access** گزینهٔ **Review proposals** را بگذارید، **Start session** و سپس **Copy session ID** را بزنید. پنجرهٔ تنظیمات را ببندید و مونتاژ را باز نگه دارید.

در PowerShell از همان پوشهٔ استخراج‌شدهٔ زریکس فرمان زیر را اجرا کنید. در پاسخ به درخواست شناسه، مقدار کپی‌شده را وارد کنید. هنگام ورود، حروف شناسه نمایش داده نمی‌شوند.

```powershell
py -3 -B .\services\ai\live_demo.py "$work"
```

نمونه وضعیت مونتاژ و تصویر نمای سه‌بعدی را می‌خواند. یک کپی از مونتاژ می‌گیرد و در فایل دیگری کشویی شمارهٔ ۶ را روی **۹۰ میلی‌متر** و بازوی شمارهٔ ۸ را روی **۹۵ درجه** می‌گذارد. برنامه فاصلهٔ کشویی تا مانع سمت راست و تداخل‌های موقعیت جدید را بررسی می‌کند. در نمونهٔ اصلی فاصله **۱۰ میلی‌متر** است و در **۱۰۵ جفت** تداخلی دیده نمی‌شود. این بررسی فقط وضعیت نهایی را می‌سنجد.

برای دیدن نتیجه، در پنجرهٔ اصلی زریکس **Review** را بزنید. نمونه حتی در حالت **Direct editing** پیشنهاد را با `apply=False` می‌فرستد و طرح فعلی را تغییر نمی‌دهد. اگر حین محاسبه طرح را تغییر دهید، پیشنهاد مبتنی بر نسخهٔ قبلی رد می‌شود. فایل‌های تازه‌ای که تا آن لحظه با موفقیت ساخته شده‌اند در پوشه باقی می‌مانند.

برای خواندن وضعیت و تصویر هر مونتاژ، بدون ساخت فایل یا ارسال پیشنهاد، فرمان زیر را اجرا کنید. فقط تعداد بایت‌های تصویر در گزارش متنی چاپ می‌شود.

```powershell
py -3 -B .\services\ai\live_demo.py "$work" --read-only
```

در برنامهٔ میزبان مقدار `live` را هنگام ساخت کلاینت به آن بدهید. این مثال یازده ابزار خواندنی را در دسترس مدل قرار می‌دهد.

```python
from getpass import getpass
from pathlib import Path
from zerix_ai import Zerix

folder = Path.home() / "Documents" / "Zerix Demo"
client = Zerix(folder, live=getpass("Zerix session ID: "), read_only=True,
               only={"zerix_live_state", "zerix_live_image", "zerix_live_draft", "zerix_live_wall",
                     "zerix_live_faces", "zerix_live_caliper", "zerix_live_delta",
                     "zerix_live_fits", "zerix_live_fit",
                     "zerix_live_fit_window", "zerix_live_fit_study"})
state = client.call("zerix_live_state")
print(state["title"], state["selectedId"], state["access"])
tools = client.tools("responses")
```

شناسهٔ ۳۲ کاراکتری نشست را فقط در اختیار میزبان محلی مورد اعتماد بگذارید. آن را در پیام مدل، سورس یا گزارش اجرا وارد نکنید. گزینهٔ `--live` نمونه برای اجرای خودکار نیز وجود دارد. وارد کردن مستقیم شناسه در فرمان ممکن است آن را در تاریخچهٔ پوسته ذخیره کند. عامل محلی شناسه را در آرگومان فرایند دریافت می‌کند. پس از شروع نشست تازه، با شناسهٔ جدید کلاینت بسازید.

| ابزار زنده | کاربرد |
|---|---|
| `zerix_live_state` | وضعیت، قطعهٔ انتخاب‌شده، دسترسی، `revision`، دوربین در `cameraPose` و نماهای ثبت‌شده در `bookmarks` |
| `zerix_live_image` | تصویر نمای فعلی یا برگهٔ نماهای ثبت‌شده با `bookmarks=True`، به‌صورت PNG در فیلد `data` با کدگذاری Base64 |
| `zerix_live_faces` | فهرست وجه‌ها با اندازهٔ صفحهٔ `count` و شروع از شمارهٔ `first` |
| `zerix_live_fits` | جست‌وجوی جفت‌های شفت و سوراخ در وضعیت فعلی مونتاژ با امکان محدود کردن شمارهٔ قطعه‌ها |
| `zerix_live_fit_study` | بازسازی چند مقدار یک پارامتر، کنترل لقی و تداخل و دریافت برگهٔ اختیاری PNG |
| `zerix_live_fit_window` | نقشهٔ دما و حاشیهٔ دو حد لقی، پیشنهاد تغییر قطر و تصویر اختیاری PNG |
| `zerix_live_fit` | محاسبهٔ حدهای لقی یک جفت با تلرانس ساخت و انبساط حرارتی و برگهٔ اختیاری PNG |
| `zerix_live_delta` | مقایسهٔ دو قطعه در دستگاه مختصات محلی یا مونتاژ و برگهٔ اختیاری PNG |
| `zerix_live_caliper` | فاصلهٔ دو وجه، کنترل تلرانس و برگهٔ اختیاری PNG |
| `zerix_live_wall` | بررسی ضخامت قطعه، دریافت آمار یک وجه با `face` و برگهٔ PNG با `image=True` |
| `zerix_live_draft` | بررسی شیب خروج قطعه از قالب در جهت مشخص و دریافت اختیاری برگهٔ PNG با `image=True` |
| `zerix_live_snapshot` | گرفتن نسخهٔ مستقل مونتاژ با نام تازه در `output` |
| `zerix_live_view` | انتخاب قطعه، تغییر نمایش و ثبت، فراخوانی یا حذف یک نمای دوربین |
| `zerix_live_propose` | ارائهٔ فایل `input` برای بازبینی یا اعمال مستقیم با `apply=True` در صورت داشتن مجوز |
| `zerix_live_history` | بازگرداندن یا تکرار تغییر با `action="undo"` یا `action="redo"` در حالت ویرایش مستقیم |

برای سیزده ابزار آخر مقدار `revision` را از وضعیت مبنای همان کار بگیرید. این مقدار با `expectedSha256` تفاوت دارد. اولی به نسخهٔ مونتاژ باز و دومی به محتوای فایل ورودی مربوط است. اگر نسخه قدیمی شد، ابتدا مونتاژ را دوباره بررسی کنید و پیشنهاد را از نو بسازید. دسترسی واقعی را پنجرهٔ زریکس کنترل می‌کند. با `read_only=True` فقط یازده ابزار اول از این جدول برای میزبان قابل استفاده‌اند. [راهنمای دسترسی هوش مصنوعی](../../docs/ai.md)

### انتخاب و ذخیرهٔ یک طرح

این نمونه را از پوشهٔ اصلی برنامه اجرا کنید. هر بار یک پوشهٔ تازه می‌سازد تا گزارش و طرح منتخب روی فایل قبلی نوشته نشوند.

```python
import json
from pathlib import Path
from shutil import copyfile
from tempfile import mkdtemp
from services.ai.zerix_ai import Zerix

work = Path(mkdtemp(prefix="zerix-study-"))
print(work)
copyfile("examples/parameters.zasm", work / "source.zasm")
files = Zerix(work)
req = json.loads(Path("examples/fit-study.json").read_bytes())
req["input"] = "source.zasm"
study = files.call("zerix_fit_study", req)
req["expectedSha256"] = study["inputSha256"]
files.call("zerix_fit_study_export", dict(req, output="study.csv"))
if study["complete"] and study["balancedIndex"] is not None:
    files.call("zerix_fit_study_save",
                dict(req, index=study["balancedIndex"], output="balanced.zasm"))
```

شمارهٔ گزینه از یک شروع می‌شود. ترتیب `values` را پس از محاسبه نگه دارید. برای ذخیره، عامل هش فایل مبنا را کنترل و گزینه را دوباره ارزیابی می‌کند. در [جلسهٔ زنده](../../docs/live.md) از کلاینت دارای دسترسی به پنجره استفاده کنید. در این مثال `client` همان کلاینت زندهٔ بخش بالا است و نمونهٔ **Shaft and housing** باید باز باشد.

```python
import json
from pathlib import Path

args = json.loads(Path("examples/fit-study.json").read_bytes())
state = client.call("zerix_live_state")
study = client.call("zerix_live_fit_study", dict(args, revision=state["revision"], image=True))
print(study["nearestIndex"], study["balancedIndex"])
```

### بررسی لقی شفت با تلرانس و دمای کاری

این مثال را از پوشهٔ اصلی برنامه اجرا کنید. شمارهٔ دو وجه از مدل خوانده می‌شود و شناسهٔ محتوای فایل در مرحلهٔ دوم کنترل می‌شود.

```python
import json
from pathlib import Path
from shutil import copyfile
from tempfile import TemporaryDirectory
from services.ai.zerix_ai import Zerix

with TemporaryDirectory() as work:
    name = "parameters.zasm"
    copyfile(Path("examples") / name, Path(work) / name)
    reader = Zerix(work, read_only=True, only={"zerix_fits", "zerix_fit"})
    scan = reader.call("zerix_fits", {"input": name, "holeId": 2, "shaftId": 1})
    pair, = scan["pairs"]
    args = {k: pair[k] for k in ("holeId", "holeFace", "shaftId", "shaftFace")}
    args.update(input=name, expectedSha256=scan["inputSha256"],
                settings=json.loads(Path("examples/fit-settings.json").read_bytes()))
    result = reader.call("zerix_fit", args)
    print(result["fit"], result["minRadialMm"], result["meetsRequirement"])
    print(result["crossingFraction"], result["requiredBoreIncreaseUm"])
```

در این مثال لقی مثبت می‌ماند اما در انتهای مسیر دما حدود ۰٫۹۴ میکرومتر از حد شعاعی موردنیاز کمتر می‌شود. `requiredBoreIncreaseUm` میزان افزایش **قطر** سوراخ در دمای مرجع را برای رعایت حد در کل مسیر، با ثابت ماندن سایر فرض‌ها، برمی‌گرداند. این مقدار حدود ۱٫۸۸ میکرومتر است. مدل خودکار تغییر نمی‌کند. [فرض‌های تحلیل](../../docs/fit.md) · [اجرای زنده](../../docs/live.md#fit)

### مقایسهٔ ابعاد و حجم دو نسخه

مثال زیر را از پوشهٔ اصلی بستهٔ نصب‌شده اجرا کنید. دو فایل محفظه در یک پوشهٔ موقت کپی می‌شوند. دسترسی عامل فقط برای خواندن همان پوشه است. در این مثال، تغییر قطر از ۵۲ به ۵۴ میلی‌متر روی یک جفت استوانه تشخیص داده می‌شود.

```python
from pathlib import Path
from shutil import copyfile
from tempfile import TemporaryDirectory
from services.ai.zerix_ai import Zerix

with TemporaryDirectory() as work:
    for source in ("examples/housing.zasm", "labs/caliper/example/housing-3.step"):
        copyfile(source, Path(work) / Path(source).name)
    reader = Zerix(work, read_only=True, only={"zerix_delta"})
    pair = {"input": "housing.zasm", "candidate": "housing-3.step",
            "beforeId": 1, "afterId": 1, "toleranceMm": 0.05}
    report = reader.call("zerix_delta", pair)
    print(report["addedMm3"], report["removedMm3"])
    changes = report["changes"]
    print(changes["unmatchedBeforeIds"], changes["unmatchedAfterIds"])
    for row in changes["rows"]:
        if row["outside"]:
            print(row["type"], row["beforeMm"], row["afterMm"], row["offsetMm"])
```

برای نگهداری نتیجه از پوشهٔ دائمی و کلاینت دارای مجوز نوشتن استفاده کنید. در `zerix_delta_export` علاوه بر مقادیر `pair`، نام تازهٔ `output` و برای فایل STEP یکی از مقدارهای `added`، `removed` یا `common` را در `region` بفرستید. با قراردادن `report["inputSha256"]` در `expectedSha256` و `report["candidateSha256"]` در `expectedCandidateSha256`، عامل قبل از خروجی گرفتن تغییر هر دو فایل را بررسی می‌کند. [نمونهٔ اجرای دسته‌ای](../../examples/delta-job.json)

برای [مقایسهٔ زنده](../../docs/live.md#delta)، نمونهٔ **File → Linear stage** را باز و جلسه را شروع کنید. با کلاینت `client` بالا دو ریل یکسان را در جای واقعی و سپس در مختصات محلی بسنجید. نتیجه در حالت اول `separate` و در حالت دوم `equal` است.

```python
state = client.call("zerix_live_state")
if state["ready"]:
    rails = {"revision": state["revision"], "beforeId": 2, "afterId": 3,
             "toleranceMm": 0.05}
    for frame in ("world", "local"):
        report = client.call("zerix_live_delta", {**rails, "frame": frame})
        print(frame, report["relation"], report["changedMm3"])
```

### پیدا کردن وجه‌ها و اندازه‌گیری فاصله

از پوشهٔ اصلی زریکس این مثال را با [محفظهٔ حسگر](../../examples/housing.zasm) اجرا کنید. ابتدا بررسی می‌کنیم که شماره‌های ۱۲ و ۲۴ به دو استوانهٔ مورد نظر اشاره می‌کنند. با ارسال `expectedSha256`، اگر فایل بعد از خواندن وجه‌ها تغییر کرده باشد، عامل درخواست را رد می‌کند.

```python
from services.ai.zerix_ai import Zerix

reader = Zerix("examples", read_only=True, only={"zerix_faces", "zerix_caliper"})
source = {"input": "housing.zasm"}
page = reader.call("zerix_faces", {**source, "id": 1})
faces = {f["face"]: f for f in page["faces"]}
pair = {"idA": 1, "faceA": 12, "idB": 1, "faceB": 24,
        "nominalMm": 2, "toleranceMm": 0.05}
if all(faces.get(n, {}).get("type") == "Cylinder" and
       abs(faces[n]["diameterMm"] - diameter) < 1e-6
       for n, diameter in ((12, 52), (24, 48))):
    gap = reader.call("zerix_caliper", {
        **source, **pair, "expectedSha256": page["inputSha256"],
    })
    print(gap["distanceMm"], gap["withinTolerance"])
```

برای قطعه‌های بزرگ، مقدار عددی `next` را در `first` صفحهٔ بعد بگذارید تا `next` به `None` برسد. ابزار `zerix_caliper_export` همین ورودی اندازه‌گیری و یک مسیر تازه در `output` می‌گیرد و به دسترسی نوشتن نیاز دارد. [نمونهٔ اجرای دسته‌ای](../../examples/caliper-job.json)

برای سنجش روی مدل باز، **File → Sensor housing** را پیش از شروع جلسه انتخاب کنید. از کلاینت زندهٔ بالا و متغیر `pair` مثال قبلی استفاده کنید. اگر هندسه تغییر کرده است، ابتدا وجه‌ها را دوباره بررسی کنید.

```python
state = client.call("zerix_live_state")
if state["ready"]:
    revision = state["revision"]
    page = client.call("zerix_live_faces", {"revision": revision, "id": 1})
    cylinders = {f["face"]: f["diameterMm"] for f in page["faces"]
                 if f["type"] == "Cylinder"}
    if all(abs(cylinders.get(n, 0) - diameter) < 1e-6
           for n, diameter in ((12, 52), (24, 48))):
        gap = client.call("zerix_live_caliper", {
            "revision": revision, **pair, "image": True,
        })
        print(gap["distanceMm"], gap["withinTolerance"])
```

### سنجش ضخامت و مقایسهٔ اندازه‌ها

برای بررسی محفظهٔ حسگر، **File → Sensor housing** را پیش از شروع جلسه باز کنید. با کلاینت فقط‌خواندنی بالا، اطلاعات وجه ۱۲ و برگهٔ ضخامت را روی نسخهٔ فعلی بگیرید.

```python
import base64

state = client.call("zerix_live_state")
if state["ready"]:
    check = client.call("zerix_live_wall", {
        "revision": state["revision"], "id": 1, "lowerMm": 3,
        "upperMm": 7, "mode": "surface", "face": 12, "image": True,
    })
    print(check["surface"]["thinnest"], check["coveragePercent"])
    png = base64.b64decode(check["data"], validate=True)
```

برای مقایسهٔ چهار اندازه در [فایل نمونه](../../examples/housing.zasm)، این مثال مستقل را از پوشهٔ اصلی برنامه اجرا کنید. عامل فایل را تغییر نمی‌دهد.

```python
from services.ai.zerix_ai import Zerix

reader = Zerix("examples", read_only=True, only={"zerix_wall", "zerix_wall_variants"})
request = {"input": "housing.zasm", "id": 1, "lowerMm": 3, "upperMm": 7, "mode": "surface"}
initial = reader.call("zerix_wall", request)
variants = reader.call("zerix_wall_variants", {
    **request, "expectedSha256": initial["inputSha256"],
    "parameter": "wall", "values": [2, 3, 3.5, 4],
})
for row in variants["rows"]:
    if row["ok"]:
        print(row["value"], row["assemblyMassG"], row["thinPercent"], row["coveragePercent"])
    else:
        print(row["value"], row["error"])
```

چهار ابزار ضخامت، شامل `zerix_wall_export`، گزینهٔ `mode` را می‌پذیرند. مقدار پیش‌فرض `mesh` است. در این مثال‌ها از `surface` برای اندازه‌گیری روی وجه‌های CAD استفاده می‌کنیم. `thinPercent` سهم سطح نازک و `coveragePercent` درصد سطح دارای اندازه‌گیری معتبر است. اگر هر دو طرح سطح نازک صفر دارند، پوشش و جرم را هم مقایسه کنید. برای خروجی CSV یا JSON از `zerix_wall_export` در پوشه‌ای قابل‌نوشتن استفاده کنید. [راهنمای ضخامت و محدودیت‌های روش](../../docs/wall.md)

### بررسی شیب قطعهٔ انتخاب‌شده

با کلاینت مثال بالا می‌توانید وضعیت مونتاژ باز را بخوانید و تصویر بررسی شیب را بدون جابه‌جایی دوربین یا ذخیرهٔ فایل بگیرید. برای آزمایش با محافظ کابل، **File → Panel grommet** را پیش از شروع جلسه باز کنید. باز کردن یک سند جدید به جلسهٔ فعلی پایان می‌دهد.

```python
import base64

state = client.call("zerix_live_state")
if state["ready"]:
    report = client.call("zerix_live_draft", {
        "revision": state["revision"], "id": state["selectedId"],
        "direction": [0, 0, 1], "minDeg": 3, "image": True,
    })
    print(report["shallowMm2"], report["blockedMm2"], report["reviewPercent"])
    png = base64.b64decode(report["data"], validate=True)
```

در رابط پایتون تصویر در `data` است. در MCP تصویر به‌صورت یک بخش جداگانه در پاسخ می‌آید. تحلیل زنده تا ۱۰۰ هزار مثلث را برای یک قطعه می‌پذیرد. برای بررسی [فایل نمونه](../../examples/mold.zasm) از پوشهٔ اصلی زریکس این نمونه را اجرا کنید. در این حالت فقط به ابزار فایل دسترسی می‌دهید.

```python
from services.ai.zerix_ai import Zerix

reader = Zerix("examples", read_only=True, only={"zerix_draft"})
for direction in ([1, 0, 0], [0, 1, 0], [0, 0, 1]):
    report = reader.call("zerix_draft", {
        "input": "mold.zasm", "id": 1, "direction": direction, "minDeg": 3,
    })
    print(direction, report["shallowMm2"], report["blockedMm2"])
```

برای ذخیرهٔ گزارش با `zerix_draft_export` یک پوشهٔ قابل‌نوشتن با کپی مدل انتخاب کنید و نام خروجی تازه‌ای با پسوند `.csv` یا `.json` بدهید. [توضیح روش، محدودیت‌ها و تمرین طراحی](../../docs/draft.md)

<a id="camera-bookmarks"></a>

### ثبت نمای دوربین و بازگشت به آن

این مثال را از کنار `zerix_ai.py` با همان پوشهٔ اشتراکی و با دسترسی **Review proposals** یا **Direct editing** اجرا کنید. ابتدا نمای فعلی در یک جایگاه خالی ثبت می‌شود. سپس برنامه از بالا تصویر می‌گیرد و به نمای نخست برمی‌گردد. نمای ثبت‌شده تا زمانی که سند را در این پنجره باز نگه دارید در دسترس است.

```python
from getpass import getpass
from pathlib import Path
from zerix_ai import Zerix

folder = Path.home() / "Documents" / "Zerix Demo"
client = Zerix(folder, live=getpass("Zerix session ID: "),
               only={"zerix_live_state", "zerix_live_view", "zerix_live_image"})
state = client.call("zerix_live_state")
occupied = {item["slot"] for item in state["bookmarks"]}
slot = next((i for i in range(1, 10) if i not in occupied), None)
if slot is None:
    raise RuntimeError("All nine camera slots are in use.")

def view(**fields):
    return client.call("zerix_live_view", {"revision": state["revision"], **fields})

view(bookmark={"action": "save", "slot": slot})
view(camera="Top")
try:
    top = client.call("zerix_live_image")
finally:
    restored = view(bookmark={"action": "recall", "slot": slot})
print(top["width"], top["height"], restored["cameraPose"])
```

برای نام‌گذاری، فیلد `label` را درون `bookmark` با `action="save"` بفرستید. با `action="delete"` می‌توانید یک جایگاه ثبت‌شده را خالی کنید. تغییر نما `revision` مونتاژ را عوض نمی‌کند. پیش از حذف جایگاه، فهرست را دوباره بخوانید تا مطمئن شوید هنوز نمای موردنظر در آن است. در حالت خواندنی، اطلاعات دوربین و فهرست نماها از طریق `zerix_live_state` قابل دریافت‌اند.

### برگهٔ مقایسهٔ نماها

از همان کلاینت می‌توانید یک تصویر شامل همهٔ نماهای ثبت‌شده بگیرید. این فراخوانی در حالت خواندنی هم کار می‌کند و موقعیت دوربین در پنجرهٔ کاربر را حفظ می‌کند. تصویر هر جایگاه نام و شمارهٔ همان نما را دارد. تمام نماها قطعهٔ انتخاب‌شده و تنظیمات نمایش فعلی را به کار می‌برند. دست‌کم یک نما لازم است.

```python
import base64

state = client.call("zerix_live_state")
if state["ready"] and state["bookmarks"]:
    sheet = client.call("zerix_live_image", {"bookmarks": True})
    if sheet["revision"] != state["revision"] or not sheet.get("cameraSheet"):
        raise RuntimeError("Check the assembly revision and the desktop version.")
    png = base64.b64decode(sheet["data"], validate=True)
    print(sheet["width"], sheet["height"], len(png))
```

در MCP بایت‌های PNG در بخش `image` پاسخ قرار می‌گیرند و `structuredContent.cameraSheet` برای برگه برابر `true` است. ارسال `bookmarks=False` یا حذف این گزینه فقط تصویر جاری را برمی‌گرداند.

## دریافت ابزارها برای یک مدل

با گزینهٔ `--schemas` فقط مشخصات ابزارها در خروجی استاندارد چاپ می‌شود. برای نمونه فرمان زیر تعریف ابزارهای OpenAI Responses را نشان می‌دهد.

```powershell
py -3 -B .\services\ai\demo.py "$work" --schemas responses
```

| مقدار | قالب خروجی `tools` | ورودی یک فراخوانی در `dispatch` |
|---|---|---|
| `native` | تعریف‌های اصلی زریکس همراه با `inputSchema` و مشخصات دسترسی | نام و ورودی را مستقیماً به `call` بدهید |
| `responses` | توابع OpenAI Responses | یک آیتم کامل `function_call` با `call_id` |
| `chat` | توابع OpenAI Chat Completions | یکی از آیتم‌های `message.tool_calls` |
| `anthropic` | ابزارهای Anthropic Messages | یک بلوک `tool_use` |
| `gemini` | تعریف توابع Gemini با `parametersJsonSchema` | یک بخش پیام که `functionCall` دارد |

این قالب‌ها برای بدنهٔ JSON درخواست و پاسخ هستند. اگر از کتابخانهٔ ارائه‌دهنده استفاده می‌کنید، شیء دریافتی را ابتدا به دیکشنری با همان کلیدهای JSON تبدیل کنید. در قالب‌های OpenAI، گزینهٔ `strict` خاموش است تا ورودی‌های اختیاری اجباری نشوند. اعتبارسنجی هندسه و فیلدها در زریکس انجام می‌شود.

## فراخوانی از برنامهٔ میزبان

این کد را از کنار فایل `zerix_ai.py` اجرا کنید. مقدار `folder` را به پوشهٔ نمونه تغییر دهید. نمونه با مجوز خواندن فقط یک ابزار را در اختیار مدل قرار می‌دهد.

```python
from pathlib import Path
import json
from zerix_ai import Zerix

folder = Path.home() / "Documents" / "Zerix Demo"
model = max(folder.glob("support-*.zasm"), key=lambda p: p.stat().st_mtime)
client = Zerix(folder, read_only=True, only={"zerix_mass"})

report = client.call("zerix_mass", {"input": model.name})
print(report["massG"], report["centerMm"])

tools = client.tools("responses")
item = {
    "type": "function_call",
    "call_id": "example_1",
    "name": "zerix_mass",
    "arguments": json.dumps({"input": model.name}),
}
reply = client.dispatch("responses", item)
print(reply["call_id"], json.loads(reply["output"])["massG"])
```

اینجا `item` یک درخواست نمونه است تا بتوانید کل رفت‌وبرگشت را بدون مدل ابری امتحان کنید. در اتصال واقعی، برنامهٔ میزبان فهرست `tools` را به ارائه‌دهنده می‌دهد، درخواست کامل را از مدل می‌گیرد و پس از بررسی آن، `dispatch` را فراخوانی می‌کند. پاسخ این تابع را در جایگاه نتیجهٔ ابزار به همان گفتگو برگردانید. شناسهٔ فراخوانی حفظ می‌شود. مسئولیت ارسال پیام، مدیریت حساب و کلید، کنترل تعداد درخواست‌ها و تصمیم دربارهٔ ارسال داده‌های پروژه به سرویس بیرونی با برنامهٔ میزبان است. این رابط هیچ پیامی روی شبکه نمی‌فرستد.

## دسترسی، فایل‌ها و خطاها

- مسیرهای `workspace`، `agent`، `blender` و `freecad` را میزبان انتخاب می‌کند. برای دو مورد آخر فایل‌های اجرایی مورد اعتماد Blender و FreeCADCmd را بدهید. این تنظیمات را از ورودی مدل نگیرید.
- در هر پروژه پوشهٔ جداگانه انتخاب کنید. در ورودی ابزارها فقط نام فایل مانند `sample.zasm` بدهید. برای خروجی نام تازه انتخاب کنید. `read_only=True` ساخت فایل، تغییر نما و ویرایش زنده را غیرفعال می‌کند. `only` ابزارهای قابل فهرست و اجرا را محدود می‌کند.
- ابزارها هنگام ساخت `Zerix` کشف می‌شوند. پس از نصب نسخهٔ تازه، یک نمونهٔ جدید از کلاس بسازید.
- برای پاسخ‌های جریانی، ابتدا تمام بخش‌های هر فراخوانی را جمع‌آوری کنید. هر درخواست را یک بار اجرا کنید. اگر فراخوانی دوم به نتیجهٔ اول وابسته است، ابتدا موفقیت مورد اول را بررسی کنید.
- شکست `call` باعث `ZerixError` می‌شود. `dispatch` این خطا را در نتیجهٔ ابزار و با `ok=false` برمی‌گرداند. قالب فراخوانی نامعتبر خطای `ValueError` می‌دهد. زمان انتظار پیش‌فرض ۳۶۰ ثانیه برای هر فرایند است. اگر مهلت تمام شد، پیش از تکرار درخواست وضعیت فایل‌ها و مونتاژ باز را بررسی کنید. ممکن است درخواست پیشین اجرا شده باشد. خروجی‌های مراحل موفق قبلی باقی می‌مانند.

## انتخاب طرح بر اساس جرم و فاصله

[نمونهٔ مطالعهٔ لقی](fit_study.py) سه قطر و سه لقی شعاعی را در یک فراخوانی مقایسه می‌کند. از بین طرح‌هایی که قطرشان حداقل ۲۴ و فاصلهٔ واقعی محور و محفظه حداقل ۰٫۱۵ میلی‌متر است، کم‌جرم‌ترین را برمی‌گزیند. سپس با بررسی تداخل همهٔ جفت‌ها نتیجه را کنترل می‌کند. این معیارهای نمونه را برای مسائل مهندسی خودتان بازبینی کنید.

```powershell
$work = Join-Path ([Environment]::GetFolderPath("MyDocuments")) ("Fit-" + [guid]::NewGuid().ToString("N"))
New-Item -ItemType Directory -Path $work | Out-Null
py -3 -B .\services\ai\fit_study.py "$work"
```

[راهنمای فرمول‌ها، خروجی CSV و کاربرد زنده](../../docs/parameters.md) · [گردش کار بدون پایتون](../../examples/parameters-job.json)

## ساخت صفحه با اسکچ مقید و تاریخچهٔ عملیات

در پوشهٔ اصلی برنامه، با پایتون [نمونهٔ ساخت صفحه](plate_design.py) را اجرا کنید. فایل‌ها با پیشوند یکتا در پوشهٔ کاری ساخته می‌شوند.

```powershell
$work = Join-Path $env:TEMP ("Zerix-" + [guid]::NewGuid())
New-Item -ItemType Directory -Path $work | Out-Null
python .\services\ai\plate_design.py "$work" --agent .\zerix-agent.exe
```

این مثال یک صفحهٔ ۱۰۰ میلی‌متری، شیار، حفره، دو سوراخ و دو پیچ می‌سازد. فاصلهٔ مراکز پیچ‌ها ابتدا ۷۶ و پس از تغییر طول به ۱۳۰، برابر ۱۰۶ میلی‌متر می‌شود. اسکریپت پیش از تولید STEP و PNG بررسی می‌کند که هر سه جفت ارزیابی شده باشند و تداخلی تشخیص داده نشده باشد. [راهنمای برش و DXF](../../docs/machining.md) · [نمونهٔ ۱۱ مرحله‌ای بدون پایتون](../../examples/machining-job.json)

## مقایسهٔ مقاطع و گزارش تعاملی فارسی

از پوشهٔ برنامه با پایتون [مثال مطالعهٔ سطح](section_study.py) را اجرا کنید. در اجرای پیش‌فرض نمونهٔ صفحهٔ ماشین‌کاری‌شده ساخته می‌شود.

```powershell
$work = Join-Path $env:TEMP ("Zerix-" + [guid]::NewGuid())
New-Item -ItemType Directory -Path $work | Out-Null
$r = python .\services\ai\section_study.py "$work" --samples 16 | ConvertFrom-Json
if ($r.ok) { Start-Process $r.html }
```

برای مدل خودتان، فایل ذخیره‌شده را در پوشهٔ کاری بگذارید و مثلاً `--input part.step --axis X --id 1 --samples 21` را به دستور پایتون اضافه کنید. شمارهٔ صفر همهٔ اجزای مونتاژ را انتخاب می‌کند. گزارش شامل جدول، نمودار تعاملی، تخمین حجم و در صورت وجود مقطع پُر، برگهٔ SVG نمونهٔ دارای کمترین مساحت غیرصفر است. فایل‌های هم‌نام JSON و SVG را برای دسترسی از پیوندهای گزارش کنار HTML نگه دارید.

[راهنمای تفسیر](../../docs/sections.md) · [مثال بدون پایتون](../../examples/section-job.json)

## پیشنهاد ضریب K برای ورق و خروجی نقشه

از پوشهٔ زریکس در PowerShell و با پایتون ۳٫۹ یا جدیدتر، [نمونهٔ کالیبراسیون](sheet_metal.py) را روی یک پوشهٔ جدید اجرا کنید.

```powershell
python .\services\ai\sheet_metal.py .\rail-test --blank-mm 185.5
```

در این تمرین برای ریل چهارخم طول اولیهٔ فرضی ۱۸۵٫۵ میلی‌متر در نظر گرفته می‌شود. اسکریپت ضریب را از `zerix_calibrate` می‌گیرد و با `zerix_edit` در یک کپی ثبت می‌کند. با `zerix_unfold` و `zerix_compare` طول خام، اثر روی جرم و نسخهٔ فایل‌ها را می‌سنجد. پس از کنترل، مدل `calibrated.zasm` و خروجی‌های `blank.dxf`، `drawing.svg` و `schedule.csv` در اختیار شما قرار دارند. هش هر فایل هم در پاسخ JSON می‌آید.

برای طرح خودتان فایل مونتاژ را در یک پوشهٔ تازه قرار دهید و `--input design.zasm --id 2` را برای انتخاب قطعهٔ ورقی دوم اضافه کنید. عدد `--blank-mm` باید طول اولیهٔ نمونه‌ای باشد که ابعاد و زاویه‌های واقعی آن را در طرح وارد کرده‌اید. در صورت خطا، فایل‌های ایجادشده در مراحل موفق قبلی باقی می‌مانند. [محدودیت‌های ورق‌کاری و تعریف دقیق زاویه](../../docs/sheet-metal.md)

## گزارش تعاملی مسیر قطعه

در یک پوشهٔ موجود حاوی `robot.zasm` و `robot.zmotion`، این فرمان فقط ابزار خواندنی `zerix_trace` را در اختیار برنامهٔ پایتون می‌گذارد. خود اسکریپت یک گزارش HTML فارسی با نام تازه در همان پوشه می‌نویسد و مسیرش را در فیلد `html` برمی‌گرداند. نصب کتابخانهٔ اضافه لازم نیست.

```powershell
python .\services\ai\trajectory.py .\examples --input robot.zasm --clip robot.zmotion --id 14 --other 1 --samples 81 --agent .\zerix-agent.exe
```

با حذف `--other` فقط مسیر مبدأ قطعه محاسبه می‌شود. با حذف `--clip` زمان‌بندی پیش‌فرض به کار می‌رود. برای بررسی برخورد، نمونه‌برداری محدودیت دارد و ممکن است برخورد میان دو زمان دیده نشود. [راهنمای استودیوی حرکت و ابزارهای MCP](../../docs/sequence.md)

## گزارش فارسی برخورد تمام قطعات در طول حرکت

در پوشهٔ اصلی زریکس این فرمان‌ها را در PowerShell اجرا کنید. دو مدل نمونه از یک فایل حرکت مشترک استفاده می‌کنند. گزارش‌ها با نام تازه در پوشهٔ `examples` نوشته می‌شوند و برای نمایش در مرورگر به اینترنت نیاز ندارند.

```powershell
foreach ($model in "fixture.zasm", "fixture-low.zasm") {
    $result = python .\services\ai\sweep.py .\examples --input $model --clip fixture.zmotion --samples 41 --clearance 4 --agent .\zerix-agent.exe | ConvertFrom-Json
    if ($LASTEXITCODE -ne 0) { throw "Sweep failed." }
    $result | Select-Object input, complete, errors, truncated, pairs, interferences, near, html
    Start-Process -FilePath $result.html
}
```

[اسکریپت گزارش](sweep.py) فقط `zerix_sweep` را در حالت خواندنی فراخوانی می‌کند. خود پایتون فایل HTML را می‌نویسد. در گزارش، برای بررسی یک جفت روی خانهٔ متناظر در نقشه بزنید یا روی خط زمان حرکت کنید. در طرح دوم فک‌ها در زمان‌های بررسی‌شده با مانع تداخل ندارند، اما فاصلهٔ ۳ میلی‌متری آن‌ها از آستانهٔ ۴ میلی‌متری کمتر است.

اگر `--clip` را حذف کنید، زمان‌بندی پیش‌فرض مونتاژ به کار می‌رود. اسکریپت به‌طور پیش‌فرض ۲۱ نمونه می‌گیرد و آستانه را ۰٫۲ میلی‌متر در نظر می‌گیرد. ابزار `zerix_sweep` در فراخوانی مستقیم به‌طور پیش‌فرض ۱۷ نمونه می‌گیرد. برای مقایسهٔ تکرارپذیر، هر دو عدد را مشخص کنید. پیش از تحلیل، کامل بودن سنجش و کوتاه نشدن فهرست را با `complete`، `errors` و `truncated` بسنجید. [توضیح شمارش و محدودیت نمونه‌برداری](../../docs/sweep.md) · [مثال بدون پایتون با فایل‌های CSV و JSON](../../examples/sweep-job.json)

### انتخاب ارتفاع مانع از روی فاصلهٔ دو فک

[نمونهٔ انتخاب مانع](fixture_study.py) با استفاده از ابزارهای عامل، شش ارتفاع را مقایسه می‌کند و پیش از ساخت GLB نتیجه را در ۱۲۱ موقعیت و با دو بررسی مستقل مسیر می‌سنجد. [روش اجرا، جدول و فایل‌های نتیجه](../../docs/sweep.md) را ببینید. با `--threshold 4` شرط پذیرش، فاصلهٔ بیشتر از چهار میلی‌متر برای هر دو فک است. در این مثال فقط دو ارتفاع ۳۸ و ۴۰ پذیرفته می‌شوند.

## تشخیص اولین عبور از حد فاصله برای یک جفت

این نمونه را از پوشهٔ اصلی زریکس در پایتون اجرا کنید. عامل فقط دو فایل موجود در `examples` را می‌خواند. در این حرکت، کشویی طی شش میلی‌ثانیه از مانع عبور می‌کند.

```python
from pathlib import Path
import sys
sys.path.insert(0, str(Path("services/ai").resolve()))
from zerix_ai import Zerix

client = Zerix(Path("examples"), read_only=True, only={"zerix_guard"})
result = client.call("zerix_guard", dict(
    input="dash.zasm", clip="dash.zmotion", a=2, b=3,
    clearanceMm=0, toleranceMs=0.1, budget=512,
))
if result["status"] == "Violation":
    print("Onset bracket (ms)", 1000 * result["possibleFrom"], 1000 * result["firstHit"])
    print("Within requested tolerance", result["resolved"])
elif result["status"] == "Clear":
    print("Gap lower bound (mm)", result["lowerBoundMm"])
else:
    print("Unresolved from (s)", result["possibleFrom"], "Budget exhausted", result["exhausted"])
```

برای ذخیرهٔ نتیجه، عامل را با امکان نوشتن اجرا کنید و در `zerix_guard_export` پارامتر `output` را با نام یک فایل تازهٔ JSON بفرستید. برای بررسی همان حرکت پس از تغییر طرح، هش هر فایل را با `expectedSha256` و `expectedClipSha256` مشخص کنید. [راهنمای محاسبه و محدودیت‌ها](../../docs/guard.md) · [مثال دسته‌ای ربات](../../examples/guard-job.json)

## پیدا کردن برخوردها و کوتاه کردن مسیر دو کشویی

[نمونهٔ پایتون](audit.py) ابتدا مدل **Twin shuttle** و برنامهٔ حرکت هر دو کشویی را می‌سازد. از پوشهٔ اصلی زریکس در PowerShell اجرا کنید.

```powershell
$work = Join-Path ([Environment]::GetFolderPath("MyDocuments")) "Zerix Shuttle"
New-Item -ItemType Directory -Force -Path $work | Out-Null
py -3 -B .\services\ai\audit.py "$work"
```

برای اجرای اسکریپت از مخزن سورس، مسیر عامل نصب‌شده را با `--agent` بدهید. هر اجرا یک پیشوند تازه دارد. با فیلدهای نتیجه می‌توانید فایل‌ها را در همین پوشه پیدا کنید.

| فیلد | نتیجه |
|---|---|
| `input` و `originalClip` | مونتاژ شش‌قطعه‌ای و حرکت اولیه |
| `before` | گزارش ۹ جفت دارای حرکت نسبی و دو برخورد در مسیر اول |
| `firstPose` | مونتاژ قابل ویرایش در اولین تماس یا تداخل ثبت‌شدهٔ قطعات ۴ و ۵ در حدود ۳۰۲ میلی‌ثانیه |
| `revisedClip` | حرکت جدید هر دو کشویی پس از کاهش طول مسیر |
| `after` و `animation` | گزارش بررسی دوباره و مدل متحرک GLB با مسیر کوتاه‌شده |

پس از بررسی اولین وضعیت با `zerix_pair`، برنامه برای هر کشویی زمان توقف را یک میلی‌ثانیه پیش از ابتدای بازهٔ احتمالی تماس همان جفت قرار می‌دهد. سپس فهرست جفت‌ها را با مسیر جدید دوباره بررسی می‌کند. خروجی GLB تنها وقتی ساخته می‌شود که هر ۹ جفت برای حد فاصلهٔ صفر نتیجهٔ `Clear` داشته باشند. در این مثال طول مسیر مفید کاهش می‌یابد. مدل حرکت صلب، زمان ترمز یا اینرسی را محاسبه نمی‌کند.

### محدود کردن دامنهٔ بررسی و اندازهٔ پاسخ

ابزار `zerix_audit` خواندنی است. برای ثبت JSON در فایلی تازه از `zerix_audit_export` استفاده کنید. با `summaryOnly=True` پاسخ ابزار در هر دو حالت فقط خلاصه و مشخصات قطعات را دارد. مقدار `rowsOmitted` در پاسخ برابر `true` می‌شود و گزارش ذخیره‌شده همچنان تمام ردیف‌های انتخاب‌شده را دارد.

برای مقایسهٔ دامنه‌ها، [مثال دسته‌ای هفت‌مرحله‌ای](../../examples/audit-job.json) را در یک پوشهٔ خالی اجرا کنید. در این مثال نام فایل‌های خروجی ثابت‌اند. حالت `moving` جفت‌های دارای حرکت نسبی را بررسی می‌کند. در `all` تماس‌های ثابت با پایه هم در ثانیهٔ صفر به حساب می‌آیند. با `cross` می‌توانید فقط جفت‌های بین دو گروه غیرتهی و بدون عضو مشترک را بررسی کنید. در مثال زیر `client` یک نمونه از کلاس `Zerix` در پوشهٔ خروجی مثال دسته‌ای است.

```python
result = client.call("zerix_audit", dict(
    input="shuttle.zasm", clip="shuttle.zmotion",
    scope="cross", groupA=[2, 4], groupB=[3, 5], summaryOnly=True,
))
if not result["complete"] or result["errors"] or not result["resolved"]:
    print("Review the full report before using the result.")
elif result["status"] == "Violation":
    print(result["firstA"], result["firstB"], result["firstHit"], "seconds")
else:
    print(result["status"], result["selected"], "pairs")
```

در این فراخوانی دو کشویی با دو مانع مقایسه می‌شوند. جفت‌های ۲ و ۳ و نیز ۴ و ۵ هر دو به حد فاصله می‌رسند. زمان `firstHit` اولین مشاهدهٔ ثبت‌شده است. با `resolved` دقت زمانی آن و با `complete` وضعیت بررسی همهٔ جفت‌های انتخاب‌شده را کنترل کنید. اگر نتیجه `Unresolved` باشد، برای تأیید فاصله به بررسی بیشتری نیاز دارید.

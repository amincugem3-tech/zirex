# سورس‌های منتخب برای توسعهٔ زیرکس

آرشیو ۳۴ پروژهٔ مرجع از مخازن عمومی گیت‌هاب در این شاخه نگهداری می‌شود. برای اجرای برنامه به دانلود این فایل‌ها نیازی نیست. کد اصلی زیرکس و راهنمای فارسی در [شاخهٔ اصلی](https://github.com/amincugem3-tech/zirex) قرار دارند.

Each upstream work retains its own terms. Inclusion indicates a technical reference. Runtime integrations are documented on the main branch. See [the catalog](https://github.com/amincugem3-tech/zirex/blob/185e20196a30ca3066494bca917df8a930ee4c62/sources/catalog.md) for links to upstream repositories, licenses and intended uses.

* Git archives use the revisions in lock.json. The suffix in each filename is the first 12 hexadecimal characters of its upstream commit. The Fabex archive excludes the prebuilt wheels and test_data assets. To fetch these separately, follow the upstream Git link. Nested submodules and large file storage may require additional downloads.
* Check each archive against SHA256SUMS.txt. For any files ending in .part000, .part001 and so forth, concatenate the parts in numeric order before checking their combined hash.
* The matching [Windows library source packages](https://github.com/amincugem3-tech/zirex/tree/v0.1.0-winlibs.1) are kept separately.

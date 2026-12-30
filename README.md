# Resolume PDF Player (FFGL 2.2 Source Plugin)

إضافة أصلية (**FFGL 2.2 Source**) لبرنامج **Resolume Arena 7** على **Windows 10/11 (x64)** تتيح لك تشغيل وعرض ملفات **PDF** مباشرة من داخل قسم **Sources** في ريزوليوم بدون تحويل الملفات إلى صور أو فيديو.

تعتمد الإضافة على محرك **Windows.Data.Pdf** المدمج في ويندوز 10/11 (C++/WinRT)، لذلك الناتج النهائي هو **ملف واحد فقط `PDFSource.dll`** بدون أي مكتبات أو ملفات DLL خارجية.

---

## المميزات

- **اختيار الملف مباشرة**:
  - زر **`Browse PDF`** يفتح نافذة اختيار ملفات ويندوز لاختيار أي ملف `.pdf`.
  - خانة **`PDF Path`** لكتابة أو لصق مسار الملف مباشرةً.
  - زر **`Reload`** لإعادة تحميل الملف لحظيًا لو عدلت عليه أثناء العرض.
- **التنقل بين الصفحات**:
  - سلايدر **`Page`** لاختيار رقم الصفحة مباشرة.
  - أزرار **`Prev Page`** / **`Next Page`** للتنقل السريع (قابلة للربط بـ MIDI / Keyboard / OSC داخل Resolume).
  - خيار **`Loop`** للعودة لأول صفحة تلقائيًا بعد آخر صفحة.
  - خانة **`Status`** تعرض رقم الصفحة الحالية من إجمالي الصفحات (مثال: `Page 1 / 12`).
- **عرض تلقائي (Auto Play) وانتقالات ناعمة**:
  - خيار **`Auto Play`** لتشغيل الصفحات تلقائيًا.
  - **`Interval (s)`** لتحديد المدة بالثواني لكل صفحة (`0.5` إلى `60` ثانية).
  - **`Fade Time (s)`** لتحديد زمن الانتقال الناعم Crossfade بين الصفحات (`0` إلى `5` ثواني).
- **التحكم في القياس والخلفية**:
  - **`Scale Mode`**: `Fit` / `Fill` / `Stretch`.
  - **`Zoom`** للتكبير والتصغير (`0.1` إلى `5.0`).
  - **`Pan X` / `Pan Y`** لتحريك الصفحة أفقيًا ورأسيًا.
  - **`Transparent BG`** لتفعيل خلفية شفافة (Alpha) للدمج فوق الطبقات الأخرى.
  - **`BG Red` / `BG Green` / `BG Blue`** لاختيار لون الخلفية عند إيقاف الشفافية.
  - **`Quality`**: دقة العرض `1080p` / `1440p` / `4K`.
- **أداء سلس للعروض المباشرة (Live Events)**:
  - قراءة وتحويل صفحات الـ PDF تتم في **خيط عمل خلفي (Background Thread)** حتى لا يتوقف أو يقطع عرض ريزوليوم أثناء تغيير الصفحة.

---

## طريقة البناء (Build) على Windows 10/11

### الطريقة 1: البناء المحلي (الأسرع)

**المتطلبات:**
1. **Visual Studio 2019 أو 2022** مع حزمة **Desktop development with C++** (و Windows 10/11 SDK).
2. **CMake 3.20+** (موجود داخل Visual Studio أو من https://cmake.org/download/).
3. **Git** واتصال إنترنت (لجلب **Resolume FFGL SDK** تلقائيًا عبر `FetchContent`).

**الخطوات:**
1. انسخ مجلد المشروع `ResolumePDFSource` إلى جهاز ويندوز.
2. اضغط دبل كليك على ملف **`build.bat`** (أو شغّل الأوامر التالية في PowerShell / CMD):
   ```bat
   cmake -B build -A x64
   cmake --build build --config Release --parallel
   ```
3. ستجد الملف النهائي في:
   ```
   build\bin\Release\PDFSource.dll
   ```

### الطريقة 2: البناء التلقائي عبر GitHub Actions (بدون Visual Studio)

تم تضمين ملف `.github/workflows/build-windows.yml`.
ارفع المشروع على GitHub (Push)، وسيتولى GitHub بناء `PDFSource.dll` تلقائيًا على `windows-latest`، ثم يمكنك تحميله مباشرة من تبويب **Actions → PDFSource-Windows-x64**.

---

## التثبيت والتشغيل داخل Resolume Arena

1. انسخ الملف **`PDFSource.dll`** إلى مجلد إضافات FFGL الخاص بريزوليوم:
   ```
   %USERPROFILE%\Documents\Resolume Arena\Extra Effects\
   ```
   *(أو أي مجلد FFGL مضاف في `Preferences → Video → FFGL Plugin Folders`)*
2. افتح Resolume Arena (الإصدار 7 يلتقط الإضافة تلقائيًا، أو أعد تشغيله).
3. من لوحة **Sources** ابحث عن **`PDF Player`**.
4. اسحبها إلى أي Slot في الـ Layer، ثم اضغط **`Browse PDF`** لاختيار ملفك!

---

## هيكل المشروع

```
ResolumePDFSource/
├── CMakeLists.txt                       # إعداد البناء + جلب FFGL SDK تلقائيًا
├── build.bat                            # سكريبت بناء سريع على Windows
├── .github/workflows/build-windows.yml  # بناء تلقائي على GitHub Actions
├── README.md
└── src/
    ├── PdfRenderer.h / PdfRenderer.cpp  # محرك قراءة وتحويل PDF بـ Windows.Data.Pdf
    └── PDFSourcePlugin.h / .cpp         # إضافة FFGL 2.2 + Shader + Async Worker
```

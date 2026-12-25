# حد الصور (Frame Limit) وإيقاع العرض على المسارين: GLES و SDL_GPU/Vulkan

التاريخ: 25/12/2026 · الأساس: `Release-6.0.0-fix` بعد `d5e8e97` (إعادة سقوف الهاتف بعد دمج 6.0.0).

هذا المستند يسجّل ما تم التحقق منه وما تم تغييره، ولماذا، وأي شيء لم يُقَس على جهاز بعد. لا يوجد
رقم أداء مُدَّعى هنا بلا مصدر: كل رقم إما حساب من الشيفرة أو مقتبس من سجل جهاز موجود في المستودع.

---

## 1. الخلاصة

1. **السقف موجود في المحرك، ويغطي المسارين.** الحد يُطبَّق مرة واحدة في `GameEngine::execute()` بعد
   انتهاء الـ pass (`waitForRenderCap( m_maxFPS )`)، وكلا جهازي العرض (`GlesDevice9::Present` و
   `SdlGpuFrame::Present`) يُقدّم الصورة داخل `GameEngine::update()`، أي داخل ذلك الـ pass ثم يعود إلى
   الحلقة. لا يوجد مسار رسم يهرب من السقف.
2. **كان في جهاز GLES سقف ثانٍ صلب (60 Hz) فوق سقف المحرك.** لم يكن يرفع المعدل أبداً، لكنه كان يفرض
   60 حين طلب اللاعب `FrameRateLimit=Off` أو شغّل `-noFPSLimit`. أُزيل، فصار للمسارين إيقاع واحد
   ومصدر واحد للحقيقة.
3. **مسار Vulkan كان ينسخ الإطار كاملاً إلى نسيج «الواجهة الأمامية» في كل `Present`** من أجل استعلام
   `GetFrontBufferData` لا يستدعيه شيء على هذه المنصّة. أُزيلت النسخة: توفير قراءة وكتابة كاملتي الإطار
   لكل صورة (25.3 MB لكل صورة عند 2640×1200، أي ~1.5 GB/s عند 60 صورة/ثانية)، و12.7 MB من ذاكرة
   الفيديو.

سقوف الهاتف الأخرى التي أعادها `d5e8e97` (سقف الجزيئات 1,500، والحد الأقصى للتصفية الخلافية، وصفوف
الخيارات) تبقى كما هي: هي **مدخلات** هذا الحد (`FrameRateLimit` → `optionFps`) وليست بديلاً عنه.

---

## 2. القاعدة: من أين تُقرأ وما تعنيه

نُقلت القاعدة إلى ملف واحد: `GeneralsMD/Code/GameEngine/Include/Common/PictureRate.h`
(`Picture_Rate_For`)، و`GameEngine.cpp` يبني مدخلاتها من حالة اللعبة فقط:

| المدخل | المصدر في المحرك | معناه |
|---|---|---|
| `noCap` | `TheGlobalData->m_noFrameRateCap` | `-noFPSLimit` |
| `headless` | `TheGlobalData->m_headless` | `-headless` |
| `turbo` | `TheGlobalData->m_turbo` | `-turbo` |
| `fastPass` | `s_passWasFast` | الـ pass الأخير نفّذ إطار منطق (تسريع الريبلاي، `-video`) |
| `inGame` / `inShell` | `TheGameLogic->isInGame()` / `isInShellGame()` | مباراة / شاشة القائمة |
| `optionFps` | `frameRateLimitForLevel( TheGlobalData->m_frameRateLimit )` | صف `FrameRateLimit` (0 = Off) |
| `logicFps` | `m_maxFPS` | معدل المنطق نفسه |
| `shellCap` | `SHELL_FRAME_RATE_CAP` = 60 | معدل القائمة حين يكون الخيار Off |

القاعدة كما هي في الشيفرة، بلا تغيير في السلوك:

- أي مفتاح «بلا سقف» (`-noFPSLimit`, `-headless`, `-turbo`, pass سريع) → **0**، ويسقط معه كل ما بعده
  حتى سقف القائمة.
- Off (0) داخل مباراة → **0**؛ Off في القائمة أو أي شاشة ليست مباراة → **60** (GitHub #153: القائمة
  ترسم أقل شيء وكانت تسخّن البطاقة أكثر من اللعب).
- السقف المختار (240/180/165/144/120/60/30) يُطبَّق في الحالتين.
- النتيجة لا تنزل تحت معدل المنطق: `fps < logicFps → fps = logicFps`، لأن المنطق يُوقَّت بساعة الحائط
  ويلحق داخل الـ pass، وانتظارٌ هنا لا يحرّك أي tick.

اختبار `test_picture_rate.cpp` (7 حالات، 24 تحققاً) يغطي هذا الجدول كاملاً، ويعمل بلا شاشة ولا جهاز.

### 2.1 صفّا الحد في التطبيق: 60 و30 فعلاً، لا ثمانية صفوف

صف `FrameRateLimit` على الهاتف ليس ثمانية مستويات: `optionEntryOrder` يعطي
`ThePhoneFrameRateLimitEntries = { 60, 30 }` فقط، و`forcePhoneOptions` يمسك 60 إلا أن يكون اللاعب قد
اختار 30. هذا ما طُلب: حدّان، 30 و 60، في خيارات التطبيق.

**لكن الشرط الذي كان يحكم ذلك كان `-touch` وحده، والتطبيق لا يمرّره أبداً**
(`LaunchArguments` يبني `-root` و`-generals` و`-xres/-yres` ومفاتيح الاتصال فقط)، و`GlobalData` يبدأ
به `FALSE` لأن التطبيق يرسم طبقة لمسه الخاصة (`SdlTouch`). النتيجة على الجهاز، قبل هذا التعديل:

- صندوق الحد يعرض **ثمانية** مستويات (Off, 240, 180, 165, 144, 120, 60, 30) لأن الفرع «الهاتفي» لم يكن
  يُنفَّذ.
- `forcePhoneOptions` كان يرجع من أول سطر، فقيمة `FrameRateLimit` تبقى ما في Options.ini، والافتراضي
  `0` = **بلا سقف داخل المباراة**. أي أن التطبيق كان يعرض صفوف سطح المكتب ويعمل بلا حد إطارات إطلاقاً.

الإصلاح: شرط واحد صريح بدل عَلَم واحد، في `Common/OptionsCatalog.h`:

| الدالة | معناها |
|---|---|
| `phoneOptionsOn( androidBuild, touchControls )` | `androidBuild \|\| touchControls` — القاعدة وحدها |
| `phoneBuildIsAPhone()` | `TRUE` حين يُبنى المحرك بـ `ZH_PLATFORM_ANDROID` |
| `phoneOptionsThisRun()` | `phoneOptionsOn( phoneBuildIsAPhone(), TheGlobalData->m_touchControls )` |

ويُقرأ في كل موضع يقود إلى صف الخيارات:

1. `optionEntryOrder` → صندوق الهاتف = 60 و 30 وحدهما.
2. `optionEntryCount` → صندوق سطح المكتب = سبعة صفوف (Off, 240, 180, 165, 144, 120, 60): صف 30 ليس
   صفاً فيه، فقيمته المدخلة تُقرأ Off (`optionValueForEntry`) لا صفاً فارغاً.
3. `clampOptionValue` → كل باب يصل إلى قيمة يمرّ من هنا: صناديق القائمة، ملف Options.ini قديم،
   إعداد جاهز، قيمة منزوعة. على الهاتف تصبح 30 كما هي، والظل فوق Medium يصير Medium، والتصفية الخلافية
   فوق 4x — أو 0 أي «اختيار البطاقة» الذي يبلغ 16x — تصير 4x. على سطح المكتب تصير 30 ستّين، وإلا فالقيمة
   كما هي.
4. `forcePhoneOptions` = `forcePhoneOptionsFor( phoneOptionsThisRun() )` → الملف الشخصي كاملاً، بلا
   استثناء `-touch`: سقف 60 (و30 لا يُلمس)، الجزيئات 1,500 وحلقة 128Ki، التصفية 4x، خريطة الظل Medium،
   الوميض الحراري وRay Traced shadows مطفأان، والصفوف المخفيّة (AO، SunShafts، MSAA، Bloom، WaterStyle،
   HudLayout، …) مثبّتة على الإطفاء في الذاكرة كما تُعرض مطفأة في الصفحة.

**ماذا يتغيّر على الجهاز فعلاً** (من قيم `GlobalData` الافتراضية، لا قياساً): التثبيت الجديد لا يتغيّر
منظره؛ الافتراضيات داخلها أصلاً — الظل `m_shadowQuality = 1` = Medium، و`m_msaaLevel = 0`،
و`m_waterStyle = 0` = Classic (الحديث خيار صريح)، و`m_rtShadows = FALSE`، وحدّ الجزيئات `0`. الذي
يتغيّر ثلاثة: التصفية من «ما تمنحه البطاقة» (16x على حديثة) إلى 4x، وحلقة الجزيئات من 1Mi إلى 128Ki،
والوميض الحراري من تشغيل إلى إطفاء. وعلى هاتف وصلته Options.ini من سطح مكتب يصير الملف يُقرأ ويُحفظ
بصفوف الهاتف بدل أن يبقى كما هو ويُخالف الصفحة.

**التحقق**: `Tests/run_phone_options_test.sh` يُترجم `Common/OptionsCatalog.cpp` و`Common/GlobalData.cpp`
الحقيقيين (بلا تعديل) في ثنائي مضيف ويقودها: أحجام الصندوقين وكل صف على نظيره، ثم `clampOptionValue`
و`loadOptionsFromPreferences` لملف يقول 3 و16، ثم `forcePhoneOptionsFor` كاملاً مع `-touch` مطفأ
(مسار التطبيق) وأن لا شيء يتحرك على مسار سطح المكتب. و`Tests/run_frame_limit_test.sh` يبقى فحصه
المصدري لمواضع القراءة، و`test_picture_rate.cpp` يغطي القاعدة التي يُقدّم بها المساران. لا شيء هنا
مقيس على جهاز: لا GPU في هذا المضيف، وصفحة الخيارات نفسها (`OptionsMenu.cpp`) تحتاج الصدفة كلها لتُترجم،
فجانبها هو `clampOptionValue` وثلاثة فحوص مصدرية.

---

## 3. ما أُزيل من GLES ولماذا (سقف مكرر)

`GlesDevice9::Pace_Present()` كان ينتظر بـ `SDL_DelayPrecise` إلى 1.5 ms قبل خطوة 60 Hz، ويقرأ معدله من
`ZH_GLES_FPS_CAP` (افتراضياً 60، و`0` تعطّله). أُضيف في `GLES-RAW10-STREAMING-FIX.md` حين كان العرض
«غير محدود» حسب ذلك التقرير، لكنه بقي بعد أن صار سقف المحرك يعمل على الهاتف (60 في `forcePhoneOptions`).

الأثر الفعلي (مقروء من الشيفرة لا مُقاس على جهاز): على هاتف مضبوط على 60 لا يتغيّر شيء في الإيقاع —
الانتظار ينتقل من داخل الجهاز إلى الحلقة بعد `Present`، حيث تُقرأ المدخلات بعده. أما الحالتان اللتان
يطلبهما اللاعب/المطوّر صراحةً فكانتا تُخالفان:

- `FrameRateLimit = Off` على سطح مكتب بمسار GLES: المحرك يعطي 0 والجهاز يفرض 60.
- `-noFPSLimit`: نفس الشيء، وهو مفتاح القياس الذي يُقارن به الأداء.
- `GraphicsProbe` كان يضطر إلى `setenv("ZH_GLES_FPS_CAP","0")` ليقيس الجهاز بلا سقف — دليل على
  التكرار. المفتاح والسطر `GLES session pacing` أُزيلا مع المُحدِّد.

`-offscreen <hz>` في مسار Vulkan يبقى كما هو: هناك **لا يوجد** swapchain يقود بـ vsync، فالمؤقّت
`OffscreenHz` بديل عن vsync وليس سقفاً إضافياً فوق سقف المحرك، وهو خيار تطويري صريح.

---

## 4. ما أُزيل من Vulkan ولماذا (نسخة الواجهة الأمامية)

كان `SdlGpuFrame::Present` و`Present_To` ينفّذان `Copy_To_Front(commands)` بعد تسجيل الدفعة: نسخة
`SDL_BlitGPUTexture` كاملة من `BackBuffer` إلى نسيج `FrontCopy` (نفس دقّة الإطار، `COLOR_TARGET|SAMPLER`).

من يقرأها؟ `IDirect3DDevice9::GetFrontBufferData` فقط، عبر `PosixDevice9::Gpu_Download_Front`. ومن
يستدعي `GetFrontBufferData`؟

- `DX8Wrapper::_Get_DX8_Front_Buffer()`، ومن يستدعيه: `WW3D::Make_Screen_Shot` و`WW3D::Update_Movie_Capture`
  وفرع Windows داخل `captureFrameRows` — كلها داخل `#if defined(_WIN32)`/`#ifdef _WINDOWS`.
- بديل هذا المنفذ للقطة الشاشة هو `captureBackBuffer()` في `W3DDisplay.cpp`، ويقرأ **back buffer** عبر
  `GetRenderTargetData`، ولا يمرّ بالواجهة الأمامية.

أي أن النسخة كانت تُدفع كل صورة من أجل استعلام لا يمكن أن يصل على POSIX. الحساب عند 2640×1200:

- 2640 × 1200 × 4 = 12,672,000 بايت للنسخة الواحدة؛ النسخة تقرأ وتكتب = 25.3 MB لكل صورة.
- 60 صورة/ثانية = **1.52 GB/s** من عرض النطاق، إضافة إلى 12.7 MB من ذاكرة الفيديو، وعمل blit إضافي في
  نفس الـ submit بعد رسم المشهد.

بعد الإزالة صار `Gpu_Download_Front` يقرأ `Gpu->Back_Buffer()`: بين `Present` وأول رسم في الإطار التالي
يكون back buffer هو نفسه الصورة التي عُرضت، وهذا ما يعنيه front buffer في D3D9 لحظة السؤال. لا يستدعي
أحد هذا المسار اليوم، فلا سلوك مرئي يتغيّر؛ إن أُضيف له مستدعٍ لاحقاً في منتصف الإطار فسيعطي الإطار
الجاري، وهو موثّق في التعليق عند الموضع.

---

## 5. الإيقاع الكلي بعد التغيير

| المنصّة | ما يحدّ المعدل | ملاحظة |
|---|---|---|
| Android/GLES | vsync من EGL + سقف المحرك | لا مؤقّت داخل الجهاز |
| Android/Vulkan (`SDL_GPU`) | VSYNC الخاص بالـ swapchain + سقف المحرك | `SdlGpuFrame::Using_VSync()` |
| سطح مكتب بلا vsync | سقف المحرك وحده | Off/`-noFPSLimit` = بلا سقف فعلاً |
| `-offscreen <hz>` | مؤقّت `OffscreenHz` بدل vsync + سقف المحرك | خيار تطويري |

مع Off على شاشة 120 Hz يبقى المعدل 120 لأن vsync هو الحد الأعلى، ولا يمكن أن يصبح العرض غير محدود بعد
إزالة مؤقّت GLES، لأن vsync غير قابل للإيقاف على المسارين في هذا المنفذ:

- GLES: `GlesContext` يضع `SDL_GL_SetSwapInterval(1)` عند الإنشاء، و`GlesContext::Set_VSync` لا يُستدعى
  من أي مكان (المستدعي الوحيد لـ `Direct3D11_Set_VSync` هو `W3DDisplay`، وهو no-op على POSIX:
  `dx11runtime_posix.cpp`).
- SDL_GPU/Vulkan: `SdlGpuFrame::Configure_Presentation` يُستدعى دائماً بـ `VSync = true` (لا مفتاح يغيّره)،
  والـ present mode المطلوب `SDL_GPU_PRESENTMODE_VSYNC`.

أي أن أسوأ حالة بعد التغيير هي Vsync بعدد Hz الشاشة، لا رسم بلا حد.

---

## 6. التحقق

ما يعمل في هذه البيئة (بلا NDK ولا SDL ولا cmake):

- `GeneralsMD/Code/Tests/run_frame_limit_test.sh`: يبني ويشغّل `test_picture_rate.cpp` (7 حالات)، ثم
  يُثبّت بالنص: وجود السقف في الحلقة ودعاء `Picture_Rate_For`، وغياب أي سقف داخل الأجهزة
  (`ZH_GLES_FPS_CAP`، `Pace_Present`، `SDL_DelayPrecise` في مسار GLES)، وغياب `Copy_To_Front`/`FrontCopy`،
  وقراءة `GetFrontBufferData` من back buffer. مُضاف إلى `host-tests` في `.github/workflows/build-android.yml`.
- كل سكربتات `run_gles_*_test.sh` (32 سكربتاً): نجحت جميعها إلا ثلاثة تفشل لغياب
  `glslangValidator`/`spirv-cross` في هذه البيئة فقط، بعد أن تُكمل فحوصها الداخلية بنجاح (674 و310
  تحققاً) — ونفس الفشل قبل التغيير، مُتحقَّق بـ `git stash`.

ما يحتاج جهازاً (لم يُقَس هنا، ولا تُدَّعى نتائجه):

- `FrameRateLimit=30` مقابل `=60` على Adreno 810: يجب أن يظهر `RENDER CAP 30 pictures a second` مرة
  واحدة في السجل عند تغيير الخيار (`DEBUG_LOG` في `waitForRenderCap`).
- أثر إزالة نسخة الواجهة الأمامية: زمن PRESENT في `ZH_GPU_TIMING`، أو فرق `fps` بين تشغيلين متطابقين
  (متوقَّع: صفر إلى بضعة أجزاء من الملّي ثانية على GPU، وأهم أثر في الحرارة/الذاكرة).
- لقطة شاشة داخل اللعبة على Android (المفتاح/زر اللقطة) للتأكد من مسار `captureBackBuffer` بعد الإزالة.

---

## 7. الملفات الملموسة

- `GameEngine/Include/Common/PictureRate.h` (جديد): القاعدة الوحيدة.
- `GameEngine/Source/Common/GameEngine.cpp`: `renderCapFramesPerSecond` تبني المدخلات وتستدعي القاعدة.
- `GameEngineDevice/Source/PosixDevice/Render/GlesDevice9.{h,cpp}`: إزالة `Pace_Present` وعدّاداتها.
- `GameEngineDevice/Source/PosixDevice/Render/GraphicsProbe.cpp`: إزالة `setenv("ZH_GLES_FPS_CAP", ...)`.
- `GameEngineDevice/Source/PosixDevice/Render/SdlGpuFrame.{h,cpp}`: إزالة `Copy_To_Front` و`FrontCopy`.
- `GameEngineDevice/Source/PosixDevice/Render/PosixDevice9.cpp`: `Gpu_Download_Front` يقرأ back buffer.
- `Tests/test_picture_rate.cpp` (جديد)، `Tests/run_frame_limit_test.sh` (جديد)، `CMakeLists.txt`.

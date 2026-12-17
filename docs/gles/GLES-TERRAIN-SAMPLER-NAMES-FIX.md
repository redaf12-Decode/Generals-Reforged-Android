# إصلاح التضاريس السوداء والمشوهة في طبقة GLES

الفرع: `fix/gles-terrain-sampler-names`، انطلاقا من `main` عند `51947287f`.

## العَرَض

في نسخة Zero Hour على Android بواجهة GLES، تظهر الوحدات والصخور والأشجار بخاماتها بشكل سليم، بينما تظهر الأرض كلها سوداء وعليها بقع داكنة ممسوحة، وكذلك الطرق والمياه. لقطة الشاشة المرفقة بالبلاغ تُظهر هذا فوق القائمة الرئيسية.

## السبب الجذري

الدالة `SDL3_Translate_SPIRV_To_GLSL_ES` في الملف
`GeneralsMD/Code/Libraries/Source/WWVegas/WW3D2/sdl3shadercompile.cpp` تحوّل برامج المحرك المكتوبة بـ HLSL، مرورا بـ SPIR-V، إلى GLSL ES، وذلك عبر واجهة SPIRV-Cross البرمجية بلغة C. هذه الدالة تستدعي `spvc_compiler_build_combined_image_samplers` لتدمج كل خامة مع العيّنة (sampler) الخاصة بها في `sampler2D`، لكنها لا تسمّي العيّنات المدمجة بعد ذلك. عندها يكتبها SPIRV-Cross بأسماء رقمية داخلية:

```glsl
uniform highp sampler2D _129;   // terrain: المرحلة 0
uniform highp sampler2D _131;   // terrain: المرحلة 1
```

بعد ذلك تربط الدالة `GlesShaders::Introspect` كل عيّنة بمرحلة الخامة (texture stage) التي تخصها بناءً على اسمها، فتبحث عن `Texture<n>` أو عن آخر رقم في الاسم. الاسم `_129` لا يدل على أي مرحلة، لذلك تُسجَّل كل المراحل بالقيمة `SamplerLocation = -1`. ثم تتخطى `GlesDevice9::Bind_Textures` كل مرحلة موقعها سالب، فتقرأ كل عيّنات البرنامج من الوحدة 0. والنتيجة على الجهاز:

- الوحدة 0 تكون إما فارغة فتظهر الأرض سوداء، وإما تحمل ما تركه الرسم السابق فتظهر البقع المشوهة.
- البرامج الثابتة (fixed-function)، وهي التي ترسم الوحدات والأشياء، تُبنى نصوص GLSL الخاصة بها مباشرة بأسماء `Texture0` و`Texture1`، ولذلك لم تتأثر.
- المتأثر هو كل برنامج بكسل للمحرك: `terrain` و`terrainnoise` و`terrainnoise2` و`flatterrain*` و`roadnoise2` وبرامج المياه.

### لماذا لم تكشف الاختبارات السابقة الخطأ

اختبارات المظللات على الحاسوب المضيف (`run_gles_*_test.sh`) تترجم بأداة سطر الأوامر `spirv-cross`. هذه الأداة تسمّي العيّنات المدمجة تلقائيا `SPIRV_Cross_Combined<Image><Sampler>`، فكانت أسماء المراحل موجودة ونجحت الاختبارات. أما الإصدار المشحون فيستخدم واجهة C، وهذه لا تفعل ذلك. ولم يكن أي اختبار يمرّ عبر مسار الترجمة الفعلي ثم يرسم بجهاز GLES حقيقي.

## علاقة ذلك بالتقارير القديمة

- `docs/android-port/GLES-TERRAIN-BLACK-SCREEN-ROOT-CAUSE.md`: طرح الفرضيات من H1 إلى H6، وهي رفض البرنامج والضباب (shroud) وأطلس 16 بت ولون الرؤوس (diffuse) وإخفاء الأوجه (cull) والعمق. لم تكن أي منها السبب. سجلات الجهاز في `generals-logs*.zip` تُظهر `[GX-TERRAIN] shader=1/4 passes=1` و`refused=0`، أي أن البرنامج يُبنى ويُرسم، لكنه يقرأ من الوحدة الخاطئة، وهذا يتفق مع السبب الذي وجدناه هنا.
- `docs/gles/terrain-atlas-bit-order.md`: إصلاح ترتيب بتات A1R5G5B5 صحيح وما زال مطلوبا. لكن قوله إن `engine:terrain` يقرأ من `SPIRV_Cross_CombinedTexture0Sampler0` صحيح فقط لمخرجات أداة سطر الأوامر، وليس للمسار المشحون قبل هذا الإصلاح.

## التغييرات

1. `GeneralsMD/Code/Libraries/Source/WWVegas/WW3D2/sdl3shadercompile.cpp`: بعد دمج العيّنات، تمرّ الدالة على `spvc_compiler_get_combined_image_samplers` وتسمّي كل عيّنة مدمجة `SPIRV_Cross_Combined<Image><Sampler>`، وهي نفس تسمية الأداة. إذا كان اسم الخامة محذوفا، تستخدم `SPIRV_Cross_CombinedTexture<binding>` اعتمادا على رقم السجل (register). مخرجات الجهاز صارت بذلك مطابقة لما تتحقق منه الاختبارات.
2. اختبار جديد `GeneralsMD/Code/Tests/gles_terrain_draw_test.cpp` (الهدف `gles_terrain_draw_selfcheck`) يتكون من جزأين:
   - يترجم كل برامج بكسل المحرك عبر المسار المشحون (HLSL ثم SPIR-V ثم GLSL ES)، ويتحقق من أن كل `sampler2D` يحمل اسما ينتهي برقم مرحلة.
   - ينشئ `GlesDevice9` حقيقيا على نافذة SDL خارج الشاشة، ويرسم شريحة تضاريس ببرنامج `shaders\terrain.pso` وأطلسين بصيغة A1R5G5B5، ثم يقرأ البكسلات. المتوقع أن يظهر لون المرحلة 0 حيث ألفا الرأس 0، ولون المرحلة 1 حيث ألفا الرأس 1، ثم رسم ثابت للمقارنة.
   - يُرجع الاختبار 77 (تخطٍّ) إذا لم يتوفر GLES.
3. `GeneralsMD/Code/CMakeLists.txt`: إضافة الهدف والاختبار إلى بناء GLES على الحاسوب المضيف فقط (ليس على Android)، مع `SKIP_RETURN_CODE 77`.
4. `GeneralsMD/Code/BuildFingerprint.manifest`: أعيد توليده لإدراج ملف الاختبار الجديد.

## التحقق

على Mesa llvmpipe (GLES 3.2) عبر مشغّل SDL خارج الشاشة:

| الحالة | النتيجة |
|---|---|
| بدون الإصلاح | فشل: العيّنات `_129` و`_131` و... في كل برامج التضاريس والطرق والمياه، والبكسل المقروء `ffffffff` بدل الأخضر والأحمر |
| مع الإصلاح | `OK the terrain draws its atlas through the GLES device`، في ثلاث مرات تشغيل متتالية |
| مجموعة `run_gles_suite.sh` | نجحت السكربتات الثلاثون كلها (`OK all 30 GLES test scripts passed`) |

التشغيل:

```bash
bash GeneralsMD/Code/Tools/vendor.sh --no-art
cmake -S GeneralsMD/Code -B build-gles -G Ninja -DANDROID_RENDERER_BACKEND=GLES
ninja -C build-gles gles_terrain_draw_selfcheck && build-gles/gles_terrain_draw_selfcheck
```

## ما الذي كان سيمنع هذا الخطأ

كانت الاختبارات تتحقق من مترجم مختلف عن المترجم المشحون. الاختبار الجديد يغلق هذه الفجوة، لأنه يمر بنفس دالة الترجمة ونفس جهاز GLES اللذين يعمل بهما الإصدار على Android. والتوصية لأي تعديل قادم على مسار المظللات أن يُختبر بالرسم الفعلي، وليس بمقارنة النصوص فقط.

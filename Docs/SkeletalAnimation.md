# Skeletal Animation 2D — Suivi du chantier

Document de suivi (§126). À relire en début de session pour reprendre le contexte.

| Phase | État |
|---|---|
| 1 — Audit et architecture | Terminée (D1–D4 validées) |
| 2 — Skeleton et FK | Noyau terminé et testé (asset, FK, héritage, sockets, bind/rest). Instance runtime = Phase 3 avec le composant. |
| 3 — Skeletal Sprite Rendering | Terminée côté code et tests automatisés ; **validation manuelle dans l'éditeur / Play / Ship non faite** (voir §7). |
| 4 — Animation fondamentale | Terminée côté code et tests (asset, tracks, lecture, événements, blend, crossfade). Layers / Blend Spaces / Root Motion / sync = Phase 9 comme prévu. Validation manuelle en jeu non faite. |
| 5 — Skeletal Editor (Setup + Animate) | Fait. Validé à la main dans l'éditeur le 2026-12-12 (captures réelles) : §117 points 1 à 6. Point 7 (mélange Idle/Walk) : runtime C++ seulement, couvert par les tests, **non vu à l'écran**. |
| 7a — One/Two Bone IK + boucle §117 8–17 | Fait. Validé à la main le 2026-12-12 (captures réelles) : IK, socket, arme, scène, contrôle C++, Play, package Ship lancé. Non vu : différence Idle/Walk à l'œil, entrées clavier/souris dans le jeu packagé (voir §7). |
| 6 — Meshes, CPU skinning, weights | Fait (grille, grille ajustée à l'alpha, skinning linéaire CPU, auto weights, peinture, table). Validé à la main le 2026-12-12 (captures réelles). Pas fait : contour par polygone, édition des sommets, déformation animée (FFD) — voir §7. |
| 7b — CCD, FABRIK, limites, blend FK/IK, IK Rig | Fait. IK Rig = la liste de contraintes IK du `.kskel` (décision validée : pas de nouvel asset). Validé à la main le 2026-12-12 (captures réelles) dans le Skeletal Editor. Non vu à l'écran : `SetIkMix` en jeu (couvert par les tests). |
| 8 → 14 | Non commencées (8 = prochaine) |

Fichiers du chantier : `KEngine/Engine/Source/Skeletal/` (Affine2D, Skeleton, SkeletonInstance), `Components/SkeletalComponent.*`, `Tests/Skeleton*Tests.cpp`, `Tests/SkeletalAnimationTests.cpp`. Fichiers existants modifiés (ajouts seulement) : `Reflection/EngineClassHelpers.h` (include), `Reflection/EngineClassesEffects.cpp` (Describe SkeletalComponent), `Reflection/EngineClassesCategories.cpp` (Present + groupes), `Editor/Source/Tools/AssetTypes.cpp` (type Skeleton).

**Build** : le `cmake` du PATH (4.1.2) ne connaît pas VS 2026 ; utiliser celui de VS : `"C:/Program Files/Microsoft Visual Studio/18/Community/Common7/IDE/CommonExtensions/Microsoft/CMake/CMake/bin/cmake.exe" --build Build/vs2026 --target EngineTests --config Debug`. Lancer `Binaries/windows-x64/Debug/Tests/EngineTests.exe` avec `Bin/windows-x64/Debug/Editor` et `KEngine/ThirdParty/Steamworks/sdk/redistributable_bin/win64` dans le PATH.

---

## 1. Audit initial (branche `Skeleton`, commit `4d1a4c7`)

### 1.1 Socle technique

| Domaine | Constat | Conséquence pour le chantier |
|---|---|---|
| Build | CMake, `GLOB_RECURSE CONFIGURE_DEPENDS` sur `Engine/Source`, `Editor/Source/Tools`, `Tests/*.cpp`. Engine = lib statique, Editor = DLL hot-reloadée, Ship = exe. | Nouveaux fichiers pris automatiquement. Pas de modif CMake nécessaire. |
| Maths | `Transform` = TRS (`FVector2 position`, `Angle rotation`, `FVector2 scale`). `ITransformable::ComposeTransform` multiplie les scales composante par composante **sans tenir compte de la rotation de l'enfant** : le cisaillement est perdu. | Le squelette **ne doit pas** réutiliser `ComposeTransform`. Il faut une matrice affine 2×3 dédiée (§8). Les acteurs restent TRS (non touché). |
| Angles | `Angle.h` (231 l.) : type angle avec conversions. | Réutilisé pour les rotations locales des os. Interpolation angulaire "chemin court / multi-tours" à écrire (absente). |
| Géométrie | `Polygon2D` : `IsSimple`, `Triangulate()` (ear clipping), `ConvexParts`, `Contains`. | Réutilisé pour Mesh Generation (Outline → triangulation) et Bounding Attachments. |
| Rendu | SFML 3. `DrawnComponent<Component>` + `IDrawable` + `ZOrder` (caméra du level). `Vertices` enveloppe `sf::VertexArray`. `SoftBodyComponent` dessine déjà une texture déformée sur des triangles CPU. | **Précédent direct** pour le CPU skinning : `sf::VertexArray` Triangles + `sf::RenderStates{texture, shader}`. Rendu d'un personnage = 1 draw call par texture/shader contigu. |
| Shaders | `Graphics/Resources/Shader`, `ShaderEditor`, `.kmaterial`. | Slots peuvent porter un material. GPU skinning : voir D3. |
| Physique | Box2D 3.1.1 (`WorldPhysics`, `PhysicsComponent`, joints, raycasts). | Foot IK, Ragdoll, Hitboxes réutilisent `WorldPhysics`. |
| Acteurs | `SceneObject<Actor, Component>` : parent/enfants, transform local/monde, `onMove/onRotate/onScale`. | Les os **ne sont pas** des acteurs (§6). Attacher un acteur à un socket = composant qui pose la transform monde de l'acteur chaque frame. |
| Réflexion | `KCLASS`, `KCOMPONENT`, `KPROPERTY`, `KPROPERTY_AS(Type, Name, Kind)` (pickers par `PropertyType`), `KFUNCTION`, `EventList`. | Ajouter des `PropertyType` (Skeleton, SkeletalAnimation, BoneName…) pour les pickers. |
| Assets texte | `TextAssets` : cache + `Save` + `OnChanged` pour `.kanim`, `.kanimgraph`, `.kcurve`, `.kmaterial`… Format `clé = valeur` lisible, encodé/décodé par chaque type. Inclus dans le `.pak` au packaging. | **Format retenu (proposé) pour les nouveaux assets** : même mécanisme, même style. Hot reload asset gratuit via `OnChanged`. Voir D2. |
| Types d'assets éditeur | `AssetTypes::Register` (id, label, catégorie, extensions, couleur, badge, `open`, `creators`). Utilisé par Content Browser, filtres, menu Add, pickers. Extensible par plugin. | Chaque nouvel asset = une entrée `AssetTypes`. Aucun nouveau registre. |
| Undo/Redo | `EditHistory` = snapshots de **scène**. Les éditeurs d'assets (Animation Editor, Animation Graph, Curve Editor) ont **leur propre pile** : `vector<string>` de l'asset encodé, regroupement par `key`, Ctrl+Z quand la fenêtre a le focus. | Même pattern pour tous les éditeurs squelettiques (snapshot texte de l'asset, regroupement par clé → un trait de weight paint / un drag de gizmo = 1 entrée). |
| Animation existante | Flipbook : `AnimationClip` (frames d'une spritesheet), `.kanim`, `BasicAnimation<Base, Image>`, `AnimationComponentSM` + `AnimationGraph` (paramètres Bool/Int/Float/Trigger, conditions, transitions `from/to`, Any State `*`, `waitForEnd`), `.kanimgraph`. | **Conservé intact.** La State Machine (paramètres, conditions, transitions) est réutilisable telle quelle si les états référencent une source de pose générique (voir D4). |
| Courbes | `RichCurve` (clé : time, value, Constant/Linear/Cubic, tangentes Auto/User/Break, extrapolations). `CurveAsset` (.kcurve, Float/Vector/Color). | **`RichCurve` = format de track float des Skeletal Animations.** Pas de second système de keyframes. |
| Curve Editor | `CurveEditor*.cpp` (~1 800 l.) : graphe, clés, tangentes, snap, copier/coller. Mais **état global lié à un `CurveAsset` ouvert** (namespace + statiques). | Refactor nécessaire : extraire le graphe en widget opérant sur `RichCurve*` (+ undo callback) pour l'utiliser dans le Skeletal Animation Editor. Le Curve Editor actuel devient un client de ce widget. |
| Graphes de nœuds | Animation Graph Editor : boîtes + flèches dessinées à la main en ImGui (pas d'imnodes). Pas de pins typés, pas d'exécution de graphe. | Le Control Rig Graph (pins typés, compilation, exécution) n'a pas d'équivalent à réutiliser. Voir D5. |
| Gizmo / Viewport | `EditorGizmo.cpp` (move/rotate/scale, snap), `EditorCamera`, `ViewportSnapping`. | À réutiliser dans le viewport des éditeurs squelettiques (vérifier que le gizmo peut cibler autre chose qu'un acteur → probable petit refactor). |
| Outliner | Arbre complet (recherche, filtres, drag & drop, renommage inline, multi-sélection) mais typé sur les acteurs/widgets. | Skeleton Tree : réutiliser les helpers génériques (`FuzzySearch`, renommage, motion) ; l'arbre lui-même est trop spécifique aux acteurs pour être instancié tel quel. |
| Tests | Framework maison `Tests/TestFramework.h` (`TEST`, `CHECK`, `CHECK_NEAR`), exe `EngineTests` (`EXCLUDE_FROM_ALL`). | Tests mathématiques/rigging/anim ajoutés ici. |
| Plugins | `PluginManager`, `EditorPlugin::OnStartup`, `AssetTypes::Register` par plugin. | Points d'extension (solveurs, contraintes, nœuds) = registres simples enregistrables par plugin. |
| MCP | **Absent** du dépôt. | Conformément au §101 : services métier réutilisables (API C++ sur les assets), pas d'intégration MCP dans ce chantier. |
| Exclusions | `Content/TODO.txt` ne liste aucune exclusion touchant l'animation. Documentation intégrée à l'éditeur exclue (rappelé §125). | — |

### 1.2 Réutilisation identifiée

| Besoin | Réutilise |
|---|---|
| Tracks float + interpolation + tangentes | `RichCurve` |
| Easing / interpolation | `RichCurve::Eval` (Constant/Linear/Cubic) |
| Triangulation, validation polygone | `Polygon2D` |
| Rendu mesh CPU | `sf::VertexArray` + `DrawnComponent` (comme `SoftBodyComponent`) |
| Format, cache, hot reload d'assets | `TextAssets` |
| Content Browser, pickers, création | `AssetTypes`, `KPROPERTY_AS` |
| Undo des éditeurs d'assets | pattern pile de snapshots texte |
| State Machine | `AnimationGraph` (params, conditions, transitions) |
| Gizmo, caméra, snapping | `EditorGizmo`, `EditorCamera`, `ViewportSnapping` |
| Raycasts, corps, joints | Box2D via `WorldPhysics` |
| Raccourcis | `Shortcuts` (configurables) |

---

## 2. Représentation mathématique (décision technique, interne au module)

* **Pose locale d'un os** : `BoneTransform { FVector2 t; float rotation (radians, non normalisée); FVector2 scale; float shearY; }`.
  Stockée en TRS+shear pour l'animation/blending (interpolable composante par composante, rotations multi-tours conservées).
* **Matrice monde** : `Affine2D { a, b, c, d, tx, ty }` (2×3, float). Composition `world = parentWorld * local`.
  Conversion directe vers `sf::Transform` pour le rendu. Le cisaillement produit par rotation + scale non uniforme est **conservé** dans la matrice ; il n'est jamais redécomposé implicitement.
* **Modes d'héritage** (par os, sémantique exacte) :
  * `Full` : `W = P * L`.
  * `NoRotationOrReflection` : position héritée de `P`, l'axe de l'os ignore la rotation de `P` mais garde son scale (décomposition polaire de `P`).
  * `NoScale` : base de `P` orthonormalisée (rotation + signe) avant composition.
  * `NoScaleOrReflection` : idem sans le signe.
  * `TranslationOnly` : seule l'origine de l'os suit `P`.
  Ces cinq modes couvrent les cas Spine/DragonBones ; chaque mode a son test.
* **Rotation** : interpolation par différence d'angle **sans** modulo entre clés (une clé à 0 puis 720° = deux tours) ; le blending entre poses utilise la différence la plus courte (`atan2(sin, cos)`). Documenté et testé.
* **Blending** : sur les composantes TRS+shear locales, jamais sur les matrices. Scale négative : blend linéaire du scale signé (une inversion passe donc par 0 : documenté ; l'option "flip discret" est une track booléenne si besoin).
* **Additif** : `t = t_base + w*(t_add - t_ref)`, `rot = rot_base + w*(rot_add - rot_ref)`, `scale = scale_base * (1 + w*(scale_add/scale_ref - 1))`.
* **Déterminisme** : évaluation en ordre topologique fixe (os triés parent-avant-enfant dans l'asset), aucun conteneur non ordonné dans le chemin d'évaluation.

---

## 3. Architecture proposée

### 3.1 Principe

Un seul noyau de données (`Skeleton` → `Pose` → `Affine2D[]`), sur lequel se branchent animation, contraintes, IK, rig et rendu. Les assets sont immuables au runtime et partagés (`std::shared_ptr<const T>` via cache `TextAssets`). Chaque instance possède sa pose.

Les os sont référencés par **index** (`BoneIndex = uint16_t`) dans le runtime et par **id stable** (`uint32_t`, jamais réutilisé) + nom dans les fichiers. Animations, meshes, rigs stockent l'id ; la résolution id → index se fait une fois au chargement (table mise en cache, invalidée par `OnChanged`).

### 3.2 Arborescence (engine)

```
KEngine/Engine/Source/Skeletal/
  Math/        Affine2D, BoneTransform, angle helpers
  Skeleton     SkeletonAsset (.kskel) : bones, slots, sockets, skins, attachments, bind pose, constraints
  Pose         SkeletonPose (local[]), PoseOps (blend, additive, mask, mirror), BoneMask
  Animation    SkeletalAnimation (.kskanim) : tracks RichCurve + tracks discrètes + events
  Evaluator    SkeletonInstance : pose → world matrices (héritage), sockets
  Mesh         MeshAttachment data, CPU skinning (LBS)
  IK           OneBone, TwoBone, CCD, FABRIK (fonctions pures sur chaîne)
  Constraints  pile ordonnée de contraintes (pures sur la pose)
  Component    SkeletalComponent (DrawnComponent<Component>)
```

Le Control Rig, l'IK Rig, le Retargeter, le procédural et la physique viennent **après** et réutilisent ces fonctions pures.

### 3.3 Assets (première vague)

| Asset | Ext. | Contenu |
|---|---|---|
| Skeleton | `.kskel` | os (id, nom, parent, setup TRS+shear, longueur, héritage, couleur éditeur), slots (os, attachment par défaut, couleur, blend), sockets, skins → attachments (region/mesh), contraintes/IK de base. |
| Skeletal Animation | `.kskanim` | skeleton ref, durée, fps de référence, tracks os (tx, ty, rot, sx, sy, shear) en `RichCurve`, tracks slot (attachment, couleur, draw order) discrètes, events/notifies, root motion. |
| Pose | `.kpose` | sous-ensemble de transforms locales par id d'os. |

Comme Spine, **skins et attachments vivent dans le Skeleton asset** dans un premier temps (un fichier = un personnage complet). Un Skeletal Mesh séparé (`.kskmesh`) ne sera introduit que si le partage de meshes entre squelettes le justifie (décision reportée, pas bloquante).

Les assets suivants (`.kikrig`, `.kcrig`, `.kretarget`, `.kblendspace`) seront spécifiés au début de leur phase.

### 3.4 Composant

Un **seul** `SkeletalComponent` (rendu + évaluation) dans un premier temps : séparer rendu/animation n'apporte rien tant que l'architecture composant actuelle tient en un composant (comme `SoftBodyComponent`). Contient : skeleton, skin, animation ou graphe, playback, pose courante, matrices monde, buffer de vertices réutilisé. API par handles (`BoneIndex`, `SocketIndex`) avec lookup nom → index une fois.

### 3.5 Pipeline d'évaluation (par frame)

1. Paramètres → sources (anim / state machine) → poses locales.
2. Blending, layers, masques, additif → pose locale.
3. Extraction root motion (si activé) avant la suite.
4. Pile ordonnée « post-process » de la pose : contraintes, IK, rig, procédural — **un seul ordre explicite défini dans l'asset**, pas un ordre fixe codé.
5. Matrices monde (une passe topologique), sockets.
6. Skinning CPU des mesh attachments visibles (sauté si culled et non requis).
7. Draw (vertex array unique, regroupé par texture/blend).

Chaque étape écrit dans des buffers de l'instance réutilisés : zéro allocation par frame visée et mesurée.

### 3.6 Éditeurs

Une fenêtre par asset ouvert (même modèle que l'Animation Editor actuel), avec sa propre pile undo par snapshots texte. Un **Skeletal Editor** unique à modes (Setup / Mesh / Weights / Animate), à la Spine, plutôt que 5 éditeurs séparés : même viewport, même arbre, même inspecteur. L'IK Rig et le Control Rig auront leurs fenêtres plus tard.

---

## 4. Décisions nécessitant validation

| # | Sujet | Options | Recommandation |
|---|---|---|---|
**Validé le 2026-12-12 : D1 (a), D2 (a), D3 (a), D4 (a), D6 (widget) ; en Phase 8 : D5 (a) avec un canevas de nœuds ImGui maison (pas de dépendance ajoutée), D7 (a), D8 (a), D9 (a).**

| **D1** | Format Skeletal Animation vs flipbook | (a) assets séparés `.kskanim`, composant séparé ; (b) étendre `.kanim` | **(a)** : le flipbook reste intact, aucune migration. |
| **D2** | Format de fichier | (a) texte `clé = valeur` via `TextAssets` (cohérent avec l'existant, diffable, hot reload) ; (b) binaire | **(a)**. Version `version = 1` en tête pour migrations. Binaire envisageable plus tard au packaging si la taille le justifie. |
| **D3** | GPU skinning | (a) CPU uniquement (SFML `sf::Vertex` n'a pas d'attributs custom : GPU = encoder poids/indices dans couleur/UV + matrices en uniforms, ou passer en OpenGL brut) ; (b) GPU via hack d'attributs ; (c) GPU via backend OpenGL dédié | **(a)** pour toutes les phases jusqu'aux benchmarks ; décision (b)/(c) à la Phase 12 sur mesures réelles. |
| **D4** | Intégration Animation Graph | (a) réutiliser `AnimationGraph` (params/conditions/transitions) en faisant pointer les états vers des Skeletal Animations, + nœuds de blend dans la même structure ; (b) graphe de pose dédié | **(a)** pour la State Machine (Phase 4/9) ; les nœuds de blend/layers nécessitent d'étendre le format `.kanimgraph` → je présenterai le diff de format avant implémentation. |
| **D5** | Fondation des graphes (Control Rig) | (a) nouveau framework de graphe typé (pins, compilation en liste d'instructions) partagé ensuite par Animation Graph ; (b) imnodes / imgui-node-editor (MIT) pour l'UI | À trancher en Phase 8 ; pas bloquant avant. |
| **D6** | Refactor Curve Editor en widget réutilisable | nécessaire pour §39 | Oui, en Phase 5, comportement actuel conservé et testé. |
| **D7** | Stockage du Control Rig | (a) nouvel asset `.krig` pointant vers un `.kskel` ; (b) dans le `.kskel` | **(a)**, validé le 2026-12-12 : plusieurs rigs par squelette, le `.kskel` reste une donnée runtime. |
| **D8** | Exécution du rig | (a) compilé une fois par modification en liste d'instructions, événements Setup / Forward Solve / Backward Solve explicites, exécuté après l'animation et avant les contraintes IK du `.kskel` ; (b) interprété chaque frame | **(a)**, validé le 2026-12-12. Seules les boucles bornées sont permises. |
| **D9** | Découpage de la Phase 8 | (a) 8a (hiérarchie, cœur du graphe, nœuds de base, Forward Solve, éditeur, runtime) puis 8b (Backward Solve, fonctions, space switching, debugger, reste des nœuds) ; (b) tout d'un coup | **(a)**, validé le 2026-12-12. |

---

## 5. Plan (adapté aux dépendances réelles)

| Phase | Contenu | Livrable vérifiable |
|---|---|---|
| 2 | `Affine2D`, `BoneTransform`, `SkeletonAsset` (+encode/decode/validate : cycles, ids, valeurs finies), `SkeletonInstance` (héritage, monde, sockets), Bind/Rest pose. | Tests maths + round-trip fichier. |
| 3 | Slots, Region attachments, skins, draw order, `SkeletalComponent`, rendu, `AssetTypes`, pickers. | Personnage articulé dans une scène, Play + Ship. |
| 4 | `.kskanim`, tracks `RichCurve` + discrètes, playback (loop, reverse, ping-pong, seek, events aux bornes), crossfade, blend, masque, additif. | Tests anim + Idle/Walk mélangées. |
| 5 | Skeletal Editor (Setup + Animate) : arbre, création d'os, gizmo, timeline, dope sheet, widget courbe, undo. | Boucle §117 points 1–7 dans l'éditeur. |
| 7a | One/Two Bone IK (+ cible interactive), avant les meshes car requis par §117. | Boucle §117 complète (8–17). **Point d'arrêt : boucle testée avant généralisation.** |
| 6 | Mesh attachments, génération (rect/grid/outline), CPU skinning, weight paint, auto weights, weight table. | Fait sauf contour polygonal et édition de sommets (§7). |
| 7b | CCD, FABRIK, contraintes, FK/IK blend, IK Rig + éditeur. | Fait (voir §7). |
| 8–14 | Control Rig, Animation Graph avancé, procédural, retargeting/baking, extensions, intégration, polish — selon le plan §116. | |

---

## 6. Journal

| Date | Phase | Fait | Fichiers |
|---|---|---|---|
| 2026-12-12 | 1 | Audit, architecture, plan ; D1–D4 validées | `Docs/SkeletalAnimation.md` |
| 2026-12-12 | 2 | `Affine2D` (compose, inverse, décomposition exacte TRS+shear), `BoneTransform`, `SkeletonAsset` (.kskel : add/remove/rename/reparent sans cycle avec keepWorld rest+bind, sockets, Save/RestoreBindPose, Validate, Encode/Decode versionné, refus des fichiers corrompus sans lecture partielle), FK (`ComputeWorld`, 5 modes d'héritage, `LocalFromWorld`, `SocketWorld`). 16 tests, tous verts. Suite complète : 168 tests, 1 échec **préexistant** (`SettingsTests.cpp:44`, `maxFrameRate`, présent avant le chantier). | `Engine/Source/Skeletal/Affine2D.h`, `Skeleton.h`, `Skeleton.cpp`, `Tests/SkeletonTests.cpp` |
| 2026-12-12 | 3 | Slots (os, attachment de setup, couleur, blend ; ordre = draw order), Region attachments (rect de texture ou texture entière, transform locale, pivot, couleur), Skins (create/duplicate/rename/delete, combinaison), format `.kskel` étendu + validation, cache partagé `SkeletonAsset::Shared` (décodé une fois par version de `TextAssets`, échecs non répétés dans le log). `SkeletonInstance` (pose, monde, skins, attachments et couleurs par instance, draw order, construction des triangles par lots). `SkeletalComponent` (rendu, rechargement à chaud de l'asset, debug os/sockets, API C++ par index : FindBone/Slot/Socket, GetBoneWorldMatrix, GetSocketWorldMatrix/Transform, SetAttachment, SetSlotColor, SetSkins ; réflexion : propriétés skeleton (picker) / skins, fonctions SetSkins / SetAttachment pour les event lists). Type d'asset Skeleton dans le Content Browser. 11 nouveaux tests verts (dont rendu GPU réel offscreen). Suite : 179 tests, 1 échec préexistant. Engine + EditorModule compilent sans warning. | `Skeletal/SkeletonInstance.*`, `Components/SkeletalComponent.*`, `Tests/SkeletonSlotsTests.cpp` + ajouts listés en tête |
| 2026-12-12 | 4 | `SkeletalAnimation` (.kskanim : tracks d'os en `RichCurve` par canal, tracks attachment / couleur / draw order, events Notify et Notify State, validation, refus des fichiers corrompus), `AnimationBinding` (ids → indices une fois, échantillonnage sans recherche), `AnimationPlayback` (Once/Loop/PingPong, vitesse négative, seek, temps normalisé, règles d'événements), `PoseOps` (BlendPose + masque, BlendPoses pondéré, AddPose additif, BoneMask par branche). `SkeletalComponent` : PlayAnimation avec crossfade, Stop/Pause/Resume/Seek/vitesse, événements, propriétés animation/playOnStart/playMode/playbackSpeed, fonctions pour event lists. Type d'asset Skeletal Animation. Refactor : cache partagé `SharedTextAsset<T>` et helpers `TextParse` communs aux assets squelettiques. Bug trouvé par les tests et corrigé : pointeurs d'événements End pendants après changement d'animation. 15 nouveaux tests verts (dont le composant de bout en bout avec de vrais fichiers). Suite : 194 tests, 1 échec préexistant. | `Skeletal/SkeletalAnimation.*`, `AnimationPlayback.*`, `PoseOps.*`, `SharedAsset.h`, `TextParse.h`, `Tests/SkeletalAnimationTests.cpp` ; modifiés : `SkeletonInstance.*` (couleur d'animation), `Skeleton.cpp` (helpers partagés), `SkeletalComponent.*`, réflexion, `AssetTypes.cpp` |
| 2026-12-12 | 5 | Skeletal Editor (Setup : hiérarchie, création d'os à la souris, reparentage par glisser, inspecteur os / slot / images / skins / sockets, draw order, bind pose ; Animate : barre d'animation, lecture, inspecteur de pose clé, dope sheet, widget courbes, événements). D6 : Curve Editor rendu réutilisable. `SkeletalEditing` (opérations sur les clés) testé. `DrawSkeletonBatches` et `RegionQuad` extraits pour partager le rendu. Correction ContentPath. | `Editor/Source/Tools/SkeletalEditor*.cpp`, `SkeletalEditorInternal.h`, `SkeletalEditing.*`, `Tests/SkeletalEditingTests.cpp` ; modifiés : `CurveEditor.cpp`, `CurveEditorKeys.cpp`, `CurveEditorInternal.h`, `EditorTools.h`, `EditorLayer.cpp`, `AssetTypes.cpp`, `ContentPath.cpp`, `SkeletonInstance.*`, `SkeletalComponent.cpp`, `Tests/CMakeLists.txt` |
| 2026-12-12 | 5 | Test manuel dans l'éditeur (§117 points 1–6 vus à l'écran, point 7 non) ; 1 crash et 2 défauts d'ergonomie corrigés (voir §7) | `SkeletalEditorViewport.cpp`, `Content/Hero.kskel`, `Content/Hero_Idle.kskanim`, `Content/Hero_Walk.kskanim` |

| 2026-12-12 | 7a | IK One Bone / Two Bone (données `.kskel` `ik = …`, résolution après l'animation dans `SkeletonInstance::UpdateWorld`, pose d'entrée intacte), édition dans le Skeletal Editor, `SocketAttachmentComponent`, `onPoseUpdated`, dépôt d'un `.kskel` / `.kskanim` dans le viewport de scène, script `HeroController`, scène `HeroTest`. 2 bugs trouvés en test manuel et corrigés (côté de pliage, propriétés Asset perdues au chargement de scène). 13 nouveaux tests. Suite : 211 tests, 1 échec préexistant. | `Skeletal/Skeleton.*`, `Skeletal/SkeletonIK.cpp`, `SkeletonInstance.*`, `Components/SocketAttachmentComponent.*`, `SkeletalComponent.*`, `Scene/Scene.cpp`, `Core/Settings.cpp`, réflexion, `Editor/…/SkeletalEditor*.cpp`, `EditorAssets.cpp`, `Content/Scripts/HeroController.*`, `Content/Scenes/HeroTest.ka7`, `Tests/SkeletonIKTests.cpp` |

| 2026-12-12 | 6 | `MeshData` sur `RegionAttachment` (ligne `mesh =` du `.kskel`, validation, remap des poids à la suppression / au réordonnancement des os), `GridMesh` (+ cellules vides retirées d'après l'alpha), `AutoWeights`, `SetVertexWeight`, skinning dans `SkeletonInstance::BuildVertices` / `MeshPositions`. Éditeur : section Mesh de l'inspecteur d'image, bones pour Auto weights, peinture de poids (carte de chaleur, pinceau), table de poids, fil de fer et sélection par triangles dans le viewport. 9 nouveaux tests. Suite : 220 tests, 1 échec préexistant. | `Skeletal/SkeletonMesh.cpp`, `Skeleton.*`, `SkeletonInstance.*`, `Editor/…/SkeletalEditorMesh.cpp`, `SkeletalEditorViewport.cpp`, `SkeletalEditorSetup.cpp`, `SkeletalEditorInternal.h`, `Tests/SkeletonMeshTests.cpp`, `Content/Hero.kskel` |
| 2026-12-12 | 7b | `IkSolver` (OneBone, TwoBone, CCD, FABRIK) et `iterations` sur `IkConstraintData` ; chaîne = `bones[0]` → `bones[1]` (descendant à toute profondeur) ; `IkChain`, `SetIkSolver` ; limites d'angle par os (`limited`, `minRotation`, `maxRotation`, ligne `limit =`) appliquées par tous les solveurs ; ligne `ik =` à 9 champs, les fichiers à 7 champs restent lisibles ; mix par instance (`SkeletonInstance::SetIkMix`, `SkeletalComponent::SetIkMix`, fonction réfléchie `SetIkMix "ik=mix"`). Éditeur : combo Solver, End bone, Iterations, taille de chaîne, Joint limit + Min/max dans l'inspecteur d'os, arc de limite dans le viewport. 7 nouveaux tests. Suite : 227 tests, 1 échec préexistant. | `Skeletal/Skeleton.*`, `SkeletonIK.cpp`, `SkeletonInstance.*`, `Components/SkeletalComponent.*`, `Reflection/EngineClassesEffects.cpp`, `Editor/…/SkeletalEditorSetup.cpp`, `SkeletalEditorViewport.cpp`, `Tests/SkeletonChainIKTests.cpp` |

## 7. Limitations connues / problèmes restants

### Phase 7b — IK chaînes, limites, blend
Choix :
* IK Rig = les contraintes du `.kskel`, résolues dans l'ordre du fichier (une contrainte peut viser le résultat d'une précédente). Pas d'asset séparé.
* CCD et FABRIK sont résolus entièrement puis mélangés à la pose par `mix` (rotation par rotation) : un solveur itératif ne se laisse pas « doser » pas à pas. OneBone / TwoBone gardent leur dosage d'avant.
* FABRIK calcule des positions puis les convertit en rotations, os par os depuis la racine : avec des limites, la pointe peut ne pas atteindre exactement la cible (la limite gagne).
* Les limites s'appliquent à la rotation **locale** posée par l'IK (mêmes degrés que le champ Rotation) ; l'animation et le FK ne sont pas bridés.
* Cible hors de portée : FABRIK aligne la chaîne vers la cible en une passe ; CCD s'en approche passe après passe (≈ 197,5 / 200 après 10 passes dans le test, 100 passes pour être à 0,5 près).
* Changer de solveur choisit un os de fin valide (enfant direct pour TwoBone, descendant le plus profond par premiers enfants pour les chaînes) ; si l'os n'a pas d'enfant, le changement est refusé avec un avertissement et sans étape d'undo.
* Un ancien fichier à 7 champs avec un os enfant est lu comme TwoBone (son sens d'origine).

Limites :
* Pas de pôle / cible de coude pour les chaînes, pas de poids par os dans une chaîne, pas de contraintes autres que l'angle (distance, orientation) : à faire avec le Control Rig (Phase 8) si besoin.
* L'arc de limite est dessiné autour de la rotation du parent ; pour un os en mode d'héritage sans rotation, il suit la base héritée (`InheritedBasis`).

### Phase 7b — validation manuelle (2026-12-12)
Dans le Skeletal Editor, sur `Hero.kskel` (captures réelles, écran DELL) :
* Le fichier d'avant (ligne `ik` à 7 champs) s'ouvre ; ArmIK apparaît en « One bone ».
* CCD sur Arm (sans os enfant) : refusé, avertissement compté, rien changé, Undo resté grisé.
* Bone = Body puis CCD : End bone = Head, « 2 bones in the chain », Iterations visible ; le buste se penche pour que la pointe de Head rejoigne ArmTarget. FABRIK : même pose (2 os, une seule solution à portée).
* Joint limit sur Body (rest −90° → −135..−45 proposé) : le buste se penche moins, arrêté au bord −45 ; arc vert affiché à l'origine de Body.
* 4 annulations : pose et fichier revenus à l'état d'origine (la ligne `ik` est réécrite au format 9 champs, même sens ; quelques poids du mesh diffèrent au 8ᵉ chiffre par l'arrondi des flottants).
* Non vu à l'écran : `SetIkMix` en jeu, limites sur une chaîne de 3 os ou plus (couvert par les tests).

### Phase 6 — meshes et skinning
Choix :
* **Pas de nouveau type d'attachment** : un mesh est une géométrie optionnelle d'une image existante (`RegionAttachment::mesh`, vide = rectangle). Skins, slots, clés d'attachment des animations, undo, picker : inchangés.
* **Points en espace squelette à la bind pose** (la bind pose du `.kskel` existait déjà pour cela) ; uv 0..1 dans le rectangle de texture ; poids = (os, poids) sommant à 1, vide = suit l'os du slot. Rendu : `Σ poids × (monde de l'os × inverse(bind monde de l'os)) × point` (linear blend skinning), sur CPU (D3), écrit directement dans les sommets du lot, sans allocation une fois la taille atteinte.
* Conséquence : changer la bind pose (« Set bind pose from rest ») après avoir pondéré relit les points dans la nouvelle bind pose (test `Mesh_IsSkinnedAgainstTheBindPose`). Un mesh rigide (sans poids) reste identique au rectangle quelle que soit la pose.
* Format : `mesh = skin | slotId | nom de l'image | triangles | x y u v [boneId:poids ...] ; ...` après la ligne `region`. Validation : ≥ 3 sommets, triangles entiers et indices valides, valeurs finies, poids d'os existants, chacun une fois, somme 1 (±0,001). Un mesh sans image correspondante = fichier refusé.
* `GridMesh` : grille colonnes × lignes posée là où est l'image à la bind pose (identique au rectangle à l'affichage) ; option « Follow the picture's shape » : cellules sans pixel d'alpha ≥ 8 retirées. Ce n'est **pas** un contour polygonal : les bords suivent la grille.
* `AutoWeights` : distance de chaque sommet au segment de chaque os choisi (bind pose), poids ∝ 1/(d²+1), 4 os max, normalisés. Os proposés par défaut : celui du slot, son parent, ses enfants (modifiable par cases à cocher, état d'éditeur non sauvegardé).
* Peinture : pinceau en pixels écran, `force × dt × (1 − d/rayon)` par frame, ajout ou retrait ; le reste est redistribué aux autres os du sommet (`SetVertexWeight`) ; un trait = un pas d'undo. Carte de chaleur de l'os peint (bleu 0, vert 0,5, rouge 1) dessinée dans la render texture.
* Avec un mesh, Pivot et Transform de l'image sont grisés (ils ne servent qu'à refaire le mesh) et le gizmo ne la déplace pas.

Limites :
* Pas d'édition de sommets (ajout, suppression, déplacement), pas de contour polygonal, pas de déformation animée (tracks FFD) ni de lissage des poids.
* La table de poids est limitée à 63 os affichés.

### Phase 6 — validation manuelle (2026-12-12)
Éditeur relancé (build Debug neuf, exe reconstruit : la taille de `RegionAttachment` a changé), piloté à la souris, captures réelles :
1. `Hero.kskel`, slot Body (l'image du personnage) : Columns 6, Rows 10, Make mesh → « 77 vertices, 120 triangles », fil de fer et points affichés, image identique, Pivot / Transform grisés. Toutes les cellules gardées : ce rectangle de la planche a un fond opaque, l'option d'alpha n'a rien à retirer.
2. Auto weights avec les os par défaut (Root, Body, Head, Arm) : **tout le personnage s'est tordu**. Pas un défaut du skinning : Arm est tourné par l'IK (Phase 7a) vers `ArmTarget`, et sa part de poids couvrait le torse (l'os est à l'intérieur). Arm décoché, Auto weights refait : image droite, carte de chaleur cohérente (Body rouge sur l'axe du torse, bleu à la tête prise par Head).
3. Peinture de Body sur le haut de la tête : la zone passe au rouge pendant le trait, titre « Hero * » ; annulée par Undo.
4. Outil Rotate sur l'os Head (117,5°) : le haut de l'image (tête, colonne de couleurs) se replie, les jambes restent en place, transition progressive au milieu. Annulé par Undo (rotation revenue à 0).
5. Fichier : 77 sommets, 120 triangles, 77 sommets pondérés. Play sur `HeroTest` : personnage dessiné par le code du jeu avec son mesh, Idle joué, arme tenue, bras qui vise la souris. Stop.

Non vu / non fait : package Ship avec le mesh, rendu d'un mesh dont l'image utilise la texture entière (couvert par les tests seulement).
Observé : la liste par défaut d'Auto weights (enfants de l'os du slot) peut inclure un os sans rapport visuel avec l'image, comme Arm ici ; il faut alors le décocher.

### Phase 7a — IK et boucle §117 8–17
Choix :
* **Données** : `IkConstraintData` dans le `.kskel` (`ik = id | nom | os | os enfant (0 : un seul os) | os cible | mix | pliage ±1`), résolues dans l'ordre du fichier. La cible est un **os** (hors de la chaîne) : elle se déplace comme tout os, au gizmo (Setup ou Animate, donc clé-able), par une animation ou par le code. Pas de nouveau type de cible.
* **Résolution** : en espace monde, après l'animation, dans `SkeletonInstance::UpdateWorld` sur une copie de la pose (`GetSolvedPose`) ; `GetPose` reste l'entrée (animation, code), donc l'auto key de l'éditeur clé la pose FK. Tourne la matrice monde de l'os autour de son origine puis repasse en local par `LocalFromWorld` : tous les modes d'héritage, échelles et miroirs passent par le même code que la FK. Rotation gardée près de la valeur animée (jamais normalisée).
* Two Bone : loi des cosinus (longueur 1 = distance os → origine de l'enfant, longueur 2 = `length` de l'enfant × échelle monde) ; hors de portée, la chaîne pointe droit vers la cible. Mix 0..1 par contrainte.
* Contrainte impossible (enfant qui n'est pas un enfant direct, cible dans la chaîne) : **sautée et expliquée** (`IkProblem`, texte orange dans l'éditeur), pas une erreur de fichier — un reparentage peut la casser.
* `shortcut:` après chaque rotation tout le squelette est recalculé (quelques dizaines d'os : négligeable ; à restreindre au sous-arbre si les rigs grossissent).
* **Éditeur** : bouton « IK » d'un os (chaîne parent + os, ou l'os seul s'il n'a pas de parent ; crée un os cible au bout, à côté de la chaîne), section « IK constraints » (ordre de résolution), inspecteur (os, enfant, cible, mix, pliage, problème, suppression), ligne pointillée bout de chaîne → cible et cible en anneau dans le viewport.
* **Socket → acteur** : `SocketAttachmentComponent` sur l'acteur tenu (`character`, `socket`, `followScale`), réglable dans l'Inspector ou par `Attach(acteur, "Socket")`. Placé dans `SkeletalComponent::onPoseUpdated` (nouvel événement émis à la fin de son Tick) : même frame, quel que soit l'ordre des acteurs. Le composant ne place pas l'acteur en mode édition (pas de Tick) : l'arme apparaît sur la main en Play.
* Dépôt d'un `.kskel` dans le viewport de scène : acteur + `SkeletalComponent` (auparavant : avertissement « makes no actor »). Un `.kskanim` : son squelette + l'animation.
* `Content/Scripts/HeroController` (script de jeu, pas du moteur) : Gauche / Droite (ou A / D) marche + `PlayAnimation(walk, 0,2 s)`, arrêt → idle ; bouton gauche maintenu : la cible IK suit la souris (position écrite après le Tick du squelette, puis `UpdateWorld` + `onPoseUpdated` pour que bras et arme suivent dans la même frame).

Limites :
* Une pose modifiée par le code avant le Tick du squelette est écrasée par l'animation (règle de la Phase 4) : HeroController écrit après. Les couches procédurales (Phase 10) donneront un endroit prévu pour cela.
* Souris → monde dans HeroController : par la caméra du niveau, comme `GrabComponent` (la caméra libre de l'éditeur n'est pas prise en compte).
* CCD, FABRIK, contraintes d'angle, blend FK/IK par instance, IK Rig : faits en Phase 7b (voir plus haut).

### Phase 7a — validation manuelle (2026-12-12)
Éditeur relancé (build Debug neuf), piloté à la souris, captures réelles :
8. Hero > os Arm > bouton IK : contrainte `ArmIK` (Body → Arm) et os `ArmTarget` créés au bout du bras. **1er essai : tout le personnage s'est retourné** (bug, voir plus bas) ; annulé par Undo, corrigé, refait : rien ne bouge à la création.
9. Outil Move sur l'anneau de `ArmTarget` : la chaîne Body → Arm suit en direct. Sur ce rig l'os Body porte toute l'image du personnage, qui bascule donc ; contrainte passée en One Bone sur Arm dans l'inspecteur (Bone = Arm, Child = none) : l'image du bras vise l'anneau, ligne pointillée affichée.
10. Os Arm > Socket : `ArmSocket`, X = 50 (bout du bras). `Hero.kskel` contient bien les lignes `ik =` et `socket =` (12).
11. Nouvelle scène, `Hero.kskel` glissé dans le viewport → acteur Hero (SkeletalComponent) ; Add Component > Hero Controller ; acteur vide + Sprite Component (60 × 8, pivot à gauche) + Socket Attachment Component (Character = Hero, Socket = ArmSocket). Scène enregistrée `HeroTest` (13).
14–15. Play : personnage dessiné, arme (rectangle magenta) sur la main ; Droite maintenue : le personnage avance ; bouton gauche maintenu en haut à droite puis en bas : bras et arme visent en haut à droite puis vers le bas. Aucun avertissement dans le log (os cible et animations trouvés).
16. Le mélange Idle/Walk se déclenche par le code (crossfade 0,2 s) ; à cette taille d'affichage la différence de pose entre Idle et Walk n'a **pas** été distinguée à l'œil sur les captures : vérifié par l'absence d'erreur et par les tests, pas visuellement.

17. Package : `cmake --build Build/vs2026 --config Ship --target Package` (le `Ship.bat` passe par un autre dossier, `Intermediate`, avec le cmake du PATH qui ne connaît pas VS 2026) → `Binaries/windows-x64/Ship/Package/KrampusEngine`, pak 9,4 Mo contenant les données du squelette. Pour ce test seulement, `Settings > Ship > startScene` mis à `HeroTest` puis **remis à `MainMenu`** (aucune différence avec git). Jeu packagé lancé : il ouvre `HeroTest`, le personnage est dessiné avec l'arme sur la main (capture de la fenêtre du jeu). **Non testé dans le package** : marche au clavier et IK à la souris (vus en Play dans l'éditeur seulement).

Bugs trouvés et corrigés pendant ce test :
* **Création d'IK qui retourne la chaîne** : la cible était au bout du bras, mais le pliage par défaut (« positif ») était l'inverse de la pose, donc la résolution prenait la solution miroir. `AddIk` prend maintenant le côté de la pose de repos. Test `IK_NewConstraintKeepsTheRestPose`.
* **Propriétés de type Asset perdues au chargement d'une scène** (bug antérieur au chantier, type `PropertyType::Asset` du commit de base) : écrites mais jamais relues par `Scene.cpp` (ni par `Settings.cpp`). Touchait `SkeletalComponent.skeleton / animation`, mais aussi `ParticleComponent.presetFile` et `AnimationComponentSM.animationGraph`. Vu ainsi : après Stop, le Hero n'avait plus de squelette. Corrigé dans les deux lecteurs ; test `SkeletalComponent_SkeletonSurvivesASceneFile` ; vérifié à l'écran : scène rouverte au lancement avec le personnage, Play puis Stop le gardent.

### Phase 5 — choix et limites
* **D6 appliqué** : le Curve Editor n'a plus un état global unique. `CurveEditor::Scope` fait travailler toutes ses fonctions sur un autre `State` ; `State::onPushUndo` confie les pas d'undo à l'éditeur hôte ; `DrawKeyTools` / `HandleKeyShortcuts` sont sortis de la barre de la fenêtre (mêmes boutons, même ordre). La fenêtre Curve Editor appelle exactement le même code qu'avant ; rouverte à la main sur `TestCurveFloat` (affichage, barre, presets) sans modification de l'asset.
* **Un éditeur à modes** (Setup / Animate), une fenêtre par squelette, ouvert par double-clic sur un `.kskel` ou un `.kskanim` (qui ouvre son squelette en Animate). Sauvegarde au relâchement de la souris (comme l'Animation Editor), undo/redo par fichier (squelette, animation) par textes complets.
* **Auto key permanent en Animate** : la pose affichée est toujours l'animation au curseur ; toute modification (gizmo, champs) écrit une clé. Pas de mode « pose non clée ».
* Le viewport dessine avec `DrawSkeletonBatches`, la fonction du jeu (extraite du composant) dans une render texture : même rendu, modes de blend compris. `RegionQuad` (extrait de `BuildVertices`) sert au picking et au cadrage.
* Gizmo : Move / Rotate / Scale à la souris (Shift : scale uniforme) sur os, sockets et images de slot (Setup), os seulement en Animate. Pas de poignées dessinées ni de saisie au clavier pendant le geste.
* Courbes : groupes Position (X/Y), Rotation, Scale (X/Y), Shear de l'os choisi, synchronisés dans les deux sens avec les tracks (une modification ailleurs recharge le widget).
* Dope sheet : lignes par os (dépliables par canal), slots, draw order, événements ; sélection clic / Ctrl / rectangle, déplacement aimanté à la frame, copier / coller au curseur / dupliquer / inverser / mettre à l'échelle. Les opérations sont dans `SkeletalEditing` (sans ImGui) et testées.
* Ajout d'image : glisser une texture du Content Browser sur le viewport crée un slot sur l'os visé, l'image droite et à sa taille là où elle est lâchée.
* Pas encore : onion skinning (§40), motion trails (§41), poignées de tangentes en dope sheet, édition de keys d'events par glisser hors du dope sheet, renommage d'animation depuis l'éditeur, mesh / weights (Phase 6), IK (Phase 7a).
* **Bug des Phases 3–4 corrigé** : `.kskel` / `.kskanim` n'étaient pas des types connus de `ContentPath` ; le picker d'asset du `SkeletalComponent` aurait enregistré « Hero.kskel » (extension gardée), introuvable au chargement. Ajoutés (dossier d'ancien layout « Skeletons », inexistant : l'emplacement des fichiers ne change pas). Test ajouté.

### Phase 5 — validation manuelle (2026-12-12)
Éditeur lancé (`Krampus Engine.exe`, Debug), piloté à la souris, captures d'écran réelles. Fait, dans l'ordre de §117 :
1. Content Browser > Add > Skeleton → `Hero.kskel`, ouvert dans le Skeletal Editor (os Root).
2. Six os créés à l'outil Create bone et dans l'inspecteur (Root > Body > Head, Arm ; Root > LegL, LegR) : renommage, longueur, position, changement de parent (l'os reste en place).
3. et 4. `Krampus Character Sprite Sheet.png` glissé deux fois du Content Browser sur le viewport : un slot sur Body (Rect 0 290 200 300, le personnage) et un sur Arm (Rect 1220 640 60 35, l'effet de coup). Rendu texturé correct, debout, sur son os.
5. Animate > `Hero_Idle` créé (1 s, 30 fps), Body clé à 0 / 0,5 / 1 s (rotation, scale Y), lecture en boucle : valeurs interpolées observées (−86,001 à 0,496 s ; −89,996 à 0,991 s).
6. `Hero_Walk` créé, rouvert par double-clic sur l'asset (s'ouvre en Animate) ; Arm clé au gizmo Rotate (207,571° à 0,5 s, sans normalisation) et aux champs, Body clé ; onglet Curves : courbe 160 → 208 → 160 affichée et suivie par le curseur pendant la lecture ; Undo d'une clé ajoutée par erreur dans le widget de courbes : rétablie.
7. **Non fait à l'écran** : le mélange n'a pas d'interface ; il passe par `SkeletalComponent::PlayAnimation(nom, fondu)` en C++, testé par les tests unitaires (Phase 4) sur des animations de test, pas sur Hero.

Bugs trouvés et corrigés pendant ce test :
* **Crash** (violation d'accès dans `TextureOf`) en lâchant une deuxième image sur le viewport au-dessus d'une image existante : l'ajout de région pouvait déplacer la liste des régions alors que l'aperçu y gardait des pointeurs jusqu'à la frame suivante, et le contour de l'image survolée était dessiné dans la même frame. L'aperçu est maintenant reconstruit aussitôt après un ajout d'image ou d'os dans le viewport. Reproduit avant, plus reproduit après.
* Squelette neuf (Root seul, longueur 0) cadré comme 20 × 20 unités : vue à ×25, os dessinés à la main longs de 5 unités. Cadre minimal porté à 200 unités (comme le cas vide).
* En Animate, Move / Rotate / Scale pressés sur une image ne faisaient rien (une image n'a pas de transform animé) : l'outil prend maintenant l'os qui porte l'image.

Observé, non corrigé :
* Le rechargement à chaud de l'EditorModule ferme les fenêtres du Skeletal Editor (état statique du module) ; rien n'est perdu (tout est enregistré au relâchement de la souris), il faut rouvrir l'asset.
* L'outil Create bone prend pour parent l'os survolé au départ du tracé, même si un autre os est sélectionné : partir de l'origine de Root, où Body commence aussi, donne un enfant de Body. Contournement : Parent dans l'inspecteur.
* Artefacts du pilotage automatique, pas de l'éditeur : un clic « téléporté » sans survol préalable n'active pas un champ texte ImGui, et le bouton de fermeture de fenêtre demande un appui de durée réelle.

### Phase 4 — règles et limites
* **Tracks d'os = valeurs locales absolues** (pas des offsets du setup). Un os sans track garde sa rest pose. Rotation en degrés jamais normalisée : 0 → 720 = deux tours ; l'éditeur (Phase 5) posera les clés près de la précédente (`UnwrapNear`) pour que le chemin court soit le défaut.
* **Blend entre poses** : TRS+shear composante par composante, rotation et shear par le chemin court (deux animations qui diffèrent de tours entiers se mélangent comme égales — documenté), scale signé linéaire (un flip passe par 0). Jamais de blend de matrices.
* **Additif** : position/shear/rotation par différence (rotation au plus court), scale par ratio ; référence au choix (rest pose, pose, frame).
* **Événements** : règles complètes dans `AnimationPlayback.h` et testées (bornes de boucle, inverse, ping-pong, seek sans événement, Notify States toujours fermés, coût borné à 64 segments par Advance). Chaque `FiredEvent` garde son animation en vie (`shared_ptr`) : sûr même après changement d'animation.
* **Crossfade** : l'animation sortante n'émet plus d'événements dès le début du fondu (ses Notify States reçoivent leur End), ses tracks de slots s'appliquent jusqu'à mi-fondu. Poids linéaire (courbe de transition : Phase 9 avec les transitions de State Machine).
* Pistes de slots : attachment et draw order en escalier, couleur en escalier ou linéaire ; une animation ne touche que les slots qu'elle anime (les changements C++ des autres sont conservés).
* Le pose est reconstruit à chaque Tick depuis la rest pose : une modification C++ du pose avant Tick est écrasée (couches procédurales : Phase 9/10).
* Les événements sont exposés en C++ (`onAnimationEvent`, `onAnimationFinished`) ; pas encore aux event lists / KFUNCTION (Phase 13).
* Pas d'éditeur d'animation avant la Phase 5 : `.kskanim` écrit à la main (format en tête de `SkeletalAnimation.h`) ou en C++.

### Phase 3 — à valider manuellement
* Ajouter un `SkeletalComponent` à un acteur dans l'éditeur, choisir un `.kskel` (picker Asset), vérifier le rendu, `useDebug` (os/sockets), Play, Ship. Non fait par moi : seuls les tests automatisés (dont un rendu GPU offscreen relu pixel par pixel) ont été exécutés.
* Il n'y a **pas d'éditeur** de squelette avant la Phase 5 : un `.kskel` avec slots/régions s'écrit à la main (format en tête de `Skeleton.h`). « New > Skeleton » du Content Browser crée un squelette avec un os Root et le skin `default` ; double-clic l'ouvre comme texte (Windows).

### Phase 3 — choix et limites assumés
* Skins et attachments vivent dans le `.kskel` (comme Spine). Règle de combinaison : skins portés cherchés du dernier au premier, puis `default`.
* Draw order : ordre des slots de l'asset ; chaque instance a sa permutation (`GetDrawOrder`) — c'est ce que les tracks Draw Order de la Phase 4 piloteront. Le personnage entier reste un seul `IDrawable` à son `zOrder` dans l'ordre global du moteur.
* Rendu : un `draw` SFML par suite de slots partageant texture + blend (Normal/Additive/Multiply). Buffers de vertices réutilisés entre frames.
* **Non implémenté** : shader/material par slot (spec §15/§16) — reporté, aucun paramètre sans effet n'a été ajouté. Mesh/Point/Bounding/Path/Clipping attachments : Phases 6/12.
* À la sauvegarde du `.kskel`, les instances se rechargent et perdent leurs changements runtime de pose / attachments / couleurs (skins conservés).
* Les changements d'attachment depuis le C++ (`SetAttachment`) sont par nom, résolus et mis en cache par slot (pas de recherche par frame).

* Test préexistant en échec : `Settings` `maxFrameRate == 60` (indépendant du chantier, non corrigé).

* Les transforms d'acteurs (`ComposeTransform`) perdent le cisaillement : non corrigé (hors chantier, changerait le comportement des scènes existantes). Le squelette n'en dépend pas ; un personnage placé sous un parent à scale non uniforme tourné héritera de cette limite au niveau acteur.

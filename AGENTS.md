# KrampusEngine

Moteur 2D + éditeur, C++20, Windows seulement (Visual Studio 2026, CMake). SFML 3, Box2D 3.1, Dear ImGui (docking), Steamworks.

## Règles de travail

- Oronte parle **français** : réponds en français, tutoie-le. Réponses courtes et concrètes, une chose à la fois.
- **Commit seulement sur demande.**
- Pas de tutoriel ni de doc utilisateur dans le dépôt. La doc technique vit dans le vault Obsidian (section suivante).
- Une fonctionnalité visible (menu, panneau, propriété, raccourci) ajoute aussi son **tooltip** (voir « Réflexion »).
- Les fichiers de l'utilisateur ne s'écrasent pas (voir « Fichiers de l'utilisateur »).

## Vault Obsidian (la mémoire du projet)

Vault : `C:\Users\SOLE2812\Documents\Oronte Soler\OronteVault`. Projet : `10_Projets/KrampusEngine/`.
Le vault a ses propres règles (`AGENTS.md` à sa racine, `00_Meta/AGENTS.md`) : les lire avant d'écrire dedans.

- **Début de session** : lire `_État - KrampusEngine.md`, puis la note du système touché (index : `_KrampusEngine.md`, carte : `Carte du moteur.md`).
- **Pendant** : le détail d'un système est dans `Architecture/` (Vue d'ensemble, Cœur, Systèmes, Éditeur, Composants). Ne pas le recopier ici.
- **Fin de session** : une note dans `Journal/`, mise à jour de `_État`, une ligne dans `00_Meta/Journal-AGENTS.md`.
- **Décision d'architecture** (choix, abandon, essai raté) : une note dans `Décisions/`.
- **Piège ou leçon** : l'ajouter à `Architecture/1 Vue d'ensemble/Pièges et leçons - KrampusEngine.md`.
- Notes créées par Codex : `source: Codex`, `validé: false`, depuis les templates de `00_Meta/Templates/`.

## Dossiers

| Dossier | Rôle |
|---|---|
| `KEngine/Engine/` | Lib statique `Engine` : runtime, réflexion, scènes, réglages, pak. Aucun code éditeur, aucun ImGui. |
| `KEngine/Game/` | Lib OBJECT `Game` : `GameEntry.cpp` (ouvre la scène de départ) + tous les `.h/.cpp` de `Content/Scripts/**` (glob). |
| `KEngine/Editor/` | `EditorModule.dll` (Engine + Game + outils, `Source/Tools/`) et `Krampus Engine.exe` (hôte léger qui recharge la DLL à chaud). |
| `KEngine/Ship/` | `KrampusGame.exe` (sans éditeur), `PackTool`, `Launcher`, cible `Package`. |
| `KEngine/Content/` | Assets du moteur, nommés `_internal/<fichier>` dans les scènes et le code. Ne jamais supprimer. |
| `KEngine/CMake/` | `CopyDLLs.cmake`, `Package.cmake`, `Plugins.cmake`. |
| `KEngine/ThirdParty/` | SFML, Box2D, ImGui (+ imgui-SFML), Steamworks, prébuilts. |
| `Content/` | Le jeu seulement : `Audio Fonts Textures Scenes Scripts Shaders Shapes`. |
| `Plugins/` | `Plugins/<Nom>/<Nom>.kplugin` + `Source/Runtime` + `Source/Editor` + `Content/`. |
| `Settings/` | `EngineSettings.cfg`, `GameplayTags.cfg` (les deux seuls fichiers packés), `Editor/` (prefs, thème, raccourcis, imgui.ini). |
| `Saved/` | Écrit à l'exécution, hors git : `Logs/`, `Crashes/`, `Screenshots/`, `SaveGames/`, `Editor/` (undo, snapshots). Temporaire. |
| `Intermediate/` | Dossier binaire CMake, jetable. |
| `Binaries/` | `windows-x64/<Config>/{Editor,Engine,Game,Tools,Package}`. |
| `Tests/` | `EngineTests` (cible à la demande). |

Les niveaux ne sont pas du code : ce sont des scènes `.ka7` (`Content/Scenes/`). La logique de jeu = classes script dans `Content/Scripts` + actions de boutons dans les scènes.
Détail : `Dossiers du projet`.

## Build, lancement, livraison

Générateur Visual Studio 18 2026, dossier `Intermediate`, configs `Debug | Release | Ship`.

```
cmake --preset windows-vs2026
cmake --build Intermediate --config Debug
cmake --build Intermediate --config Ship --target Package   # ou File > Package Game
cmake --build Intermediate --config Debug --target EngineTests
```
- Éditeur : `Binaries/windows-x64/Debug/Editor/Krampus Engine.exe`, lancé depuis la racine (il fait `chdir` vers le dossier qui contient `Content/`).
- Fichier projet `<nom>.kproject` à la racine (hôte seulement) : `name`, `engineVersion`, `enabledPlugins`, `disabledPlugins`.
- **Hot reload** : recompiler `EditorModule` pendant que l'éditeur tourne, ou bouton Compile (F7). La scène en cours (même non sauvée) revient.
- **Ship** : SFML statique, `SHIP` défini, ni logs ni console. `Package` produit `<gameName>/` avec `<gameName>.exe` (launcher), `Binaries/` et `Content/<gameName>.pak`.
- Seule la chaîne Windows x64 / Visual Studio est supportée. Les libs prébuiltes sont `/MD` : jamais `/MT`.
- Debug `KrampusGame.exe` a besoin des DLL SFML debug : lancer avec `Binaries/windows-x64/Debug/Editor` dans `PATH`.
- Ajouter un fichier dans `Tools`, `Engine/Source` ou `Content/Scripts` : lancer `cmake --preset windows-vs2026` d'abord (le premier build peut ne pas le compiler).
- Détail : `Build, Ship et Package`, `Host, DLL et hot reload`.

## Tests

`Tests/` : mini framework (`TEST(Nom) { CHECK(...); }`), s'exécute dans un dossier temporaire (le Logger doit être `Init`). Ajouter un test avec chaque nouveau format de sérialisation ou message réseau. Lancement : `ctest --test-dir Intermediate -C Debug`.

## Systèmes (une ligne chacun, le détail est dans le vault)

- **Layers** : LevelLayer, Fade, Pause, Splash (Ship), `EditorLayer` (poussé par `EditorModule.cpp`). Mise à jour bas → haut, événements haut → bas. `SetLevelPaused` gèle le niveau (mode édition). → `Boucle de jeu et Layers`
- **BeginPlay** : `Level::StartPlay()` une fois par acteur. Dans l'éditeur il attend le premier `Engine::Tick` après Play : un acteur créé en édition n'a que ctor + `Construct()`.
- **Réflexion** (sans codegen) : `KACTOR/KCLASS/KCOMPONENT` + `KPROPERTY(Type, nom) = défaut;`. Classes moteur décrites dans `Reflection/EngineClasses*.cpp`. **Tooltip obligatoire** pour toute propriété éditable : `.Tooltip("texte")` chaîné à l'`AddProperty` (moteur, vérifié par `EngineTests`), `KTOOLTIP(nom, "texte")` (scripts), `EditorUI::Tooltip(texte)` (ImGui à la main). → `Réflexion et KPROPERTY`
- **Acteurs / composants** : `Actor` et `Widget` = `SceneObject<Self, ComponentType>`. Un acteur ne porte qu'UN composant par classe. Ctor `(Level*)` pour un acteur, `(Actor*)` pour un composant, sinon introuvable par nom. → `Acteurs, composants et SceneObject`
- **Scènes** : format SaveNode binaire `.ka7`, composants créés par nom. `Scene::Open(engine, "Nom")` change de niveau à la frame suivante. → `Scènes et fichiers ka7`
- **Réglages / assets** : `Settings/EngineSettings.cfg` (Logger, Physics, Time, Window, Audio, Ship). Les assets passent par `AssetPack` (pak) puis le disque. → `Settings et AssetPack`
- **Entrées** : toute touche est déclarée une fois dans `Managers/InputKeys.def`. Événements nommés dans `InputEvents.cpp`. `InputComponent` a des `bindings`. → `InputComponent`
- **Event lists** : `EventList` de `EventCall{cible, composant, fonction, argument}` ; fonctions via `AddFunction` ou `KFUNCTION`. → `Event lists`
- **Réseau** : SFML TCP + UDP, hôte = id 0, messages nommés, `NetworkSyncComponent`. Steam via `NetSocket`/`SteamNet`. Sockets toujours non bloquants. → `Réseau et Steam`
- **Lumières 2D** : Global / Point / Spot / ShadowCaster, `LightRenderer`. → `Lumières 2D`
- **Mouvement** : Player / Projectile / Vehicle, aides communes `MovementInternal.h`. → `Composants de mouvement`
- **Gameplay tags** : hiérarchiques, `Settings/GameplayTags.cfg`. → `Gameplay Tags`
- **Courbes** : `CurveFloat` / `CurveVector` / `CurveLinearColor` (comme les `UCurve*`) = nom d'un `Content/Curves/*.kcurve` (`CurveAssets`, `CurveAsset` à canaux, `RichCurve`), `GetFloatValue / GetVectorValue / GetColorValue(t)`. Tools > Curve Editor. → `Courbes (CurveFloat)`
- **Plugins** : `Plugins/<Nom>/`, liés statiquement (donc hot reload et Ship inchangés), activés par le `.kproject`. → `Plugins`
- **Logger** : `LOG_MSG` = jalons visibles ; Log = fichier ; Verbose/VeryVerbose = détail fréquent ; Warning = problème corrigeable ; Error = échec. Compilé hors `DEBUG`. → `Logger et crash reporter`
- **Crash reporter** : hôte seulement, écrit `Saved/Crashes/Crash_<date>/`, inactif avec un débogueur attaché.

## Éditeur (`KEngine/Editor/Source/Tools/`)

- Panneaux : Hierarchy, Inspector, Viewport, Content browser, Console, Settings. Caméra éditeur = `EditorContext::cameraCenter/cameraZoom` (jamais sauvée) ; utiliser `context.GetCameraView()` pour toute conversion monde ↔ écran. → `Panneaux de l'éditeur`
- **Undo/Redo** : appeler `ctx.history.Record(ctx, label, key)` **avant** de modifier. → `Undo Redo (EditHistory)`
- **Raccourcis** : jamais de test de touche direct, `Shortcuts::Pressed("Action")` et enregistrer dans `Shortcuts::Initialize()`. F5 vit dans l'hôte. **Sliders** : `EditorUI::SliderFloat/SliderInt`. **Couleurs** : `EditorTheme::Get/GetU32`, jamais en dur. → `Palette de commandes et raccourcis`
- Chaque outil garde son état dans un `struct XxxState { } state;` dans l'espace anonyme de son .cpp, pas de `g_` éparpillés.
- Fichiers découpés volontairement (< ~500 lignes) : Inspector, EditorLayer, Content, Network, `EngineClasses*`. Les aides partagées vont dans `*Internal.h` / `*Helpers.h`.
- Ouvrir une scène (`OpenScene`) **après** `DrawMainMenuBar` dans une frame.

## Style de code et pièges

- `Macro.h` = PCH du moteur (STL + SFML + `Types.h`, pas de `windows.h` : le définir avec `NOMINMAX` et `WIN32_LEAN_AND_MEAN`).
- Pas de `inline` sur une fonction membre définie dans sa classe, pas de `virtual` à côté de `override`, `static constexpr` (pas `static inline constexpr`). `static_cast`, `[[nodiscard]]`, `requires` directement.
- Le code par frame ne lance jamais d'exception : les gardes (division par zéro, `Sqrt` < 0, `Asin` hors [-1, 1]) sont des `assert`.
- `Float/Int/Bool/String` sont de simples alias : pas de méthodes, un `Float x;` local n'est **pas** initialisé. `String` = `std::string`.
- Ne jamais détruire un acteur ou un corps dans un callback physique : le noter, agir dans `Tick`. Ne pas garder de pointeur brut vers un autre acteur d'une frame à l'autre.
- `CameraComponent::attachedToOwner` est `false` par défaut : une caméra de script doit le mettre à `true`.
- `InputManager` lit le clavier de tout l'ordinateur : tester `GetWindowRef().HasFocus()`.
- Ne pas garder de ressource GPU/audio dans un `static` (loader-lock au déchargement de la DLL).
- Ne pas nommer une variable `_try` ni `_leave` (macros MSVC). Éviter les noms `WriteFile`, `GetClassName`.
- Git Bash transforme `/nologo` en chemin : utiliser `//nologo` ou PowerShell. Beaucoup de sources sont en LF, quelques-unes en CRLF : vérifier avant une édition multi-lignes.
- Un hot reload **sauve les réglages** : une édition à la main de `EngineSettings.cfg` pendant que l'éditeur tourne est écrasée.
- Liste complète avec les explications : `Pièges et leçons - KrampusEngine` (vault).

## Fichiers de l'utilisateur : ne pas écraser

`Content/Scenes/*.ka7`, `Settings/EngineSettings.cfg`, `Settings/Editor/*`, `Content/Scripts/**` sont modifiés par l'utilisateur dans l'éditeur et apparaissent dans `git status`. Des fichiers ou dossiers ont déjà disparu entre deux tours : revérifier avec `ls` / `git status` avant de supposer qu'ils existent. Si un dossier **suivi** par git a disparu, le `git restore` et le dire. Ne jamais « restaurer » des scènes ou des réglages sans demander.

## Vérifier son travail

1. Compiler en Debug, lancer `Krampus Engine.exe` quelques secondes, lire `Saved/Logs/log.txt`.
2. Pour l'interface : un hook temporaire (`std::getenv("KRAMPUS_...")`) + PowerShell (`mouse_event`, `keybd_event`) pilote la vraie fenêtre, capture avec `System.Drawing`, lecture de l'image avec Read. **Retirer tout hook et fichier de test ensuite.**
3. Pour Ship : lancer `Package/KrampusGame.exe` depuis une copie du dossier ailleurs. Une capture GDI d'un jeu plein écran sort noire : lire le log ou capturer depuis le moteur.

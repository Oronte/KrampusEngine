# Juicy UI

Des components de widget qui ajoutent du « juice » au HUD. Activé par défaut (Tools > Plugins pour le couper).

## Utilisation

1. Sélectionne un widget (bouton, image, texte) dans la Hierarchy.
2. Inspector > **Add Component** > tape `Juicy` > choisis un effet.
3. Lance **Play**. Les valeurs par défaut marchent déjà ; survole une propriété pour son aide.

Mets-en autant que tu veux sur le même widget : ils s'additionnent (chacun ajoute son décalage, sa taille, sa rotation et sa couleur
par-dessus le widget). Si le jeu déplace ou recolore le widget, la nouvelle valeur devient la base : rien ne se bat.

| Component | Ce qu'il fait | Réglages clés |
|---|---|---|
| `JuicyHover` | La souris passe dessus : grossit avec un ressort, se teinte, se soulève, oscille, son. | `scale`, `tint`, `lift`, `wobble`, `bounciness`, `sound` |
| `JuicyClick` | Clic : s'écrase tant qu'on tient, rebondit en s'étirant au relâché, flash, petit coup de rotation, son à hauteur variable. | `squash`, `punch`, `kick`, `flashColor`, `flash`, `sound` |
| `JuicyAppear` | Entrée au lancement : Pop, glissé (4 côtés), Fade, Spin, Drop (rebond). | `style`, `ease`, `duration`, `delay`, `distance` |
| `JuicyIdle` | Toujours vivant : flotte, respire, se balance, tourne, clignote. | `bob`, `pulse`, `sway`, `spin`, `blink` |
| `JuicyColor` | Couleurs animées : arc-en-ciel, dégradé A↔B, pulsation vers une couleur. | `mode`, `colorA`, `colorB`, `speed` |
| `JuicyTypewriter` | Le texte s'écrit lettre par lettre (accents OK), pauses sur la ponctuation, curseur, blip. Recommence quand le jeu change le texte. | `lettersPerSecond`, `punctuationPause`, `sound`, `soundEvery` |
| `JuicyCounter` | Le nombre du texte roule vers sa nouvelle valeur (« Score: 120 » → « Score: 450 »), punch + flash vert/rouge. | `duration`, `upColor`, `downColor`, `thousandsSeparator` |
| `JuicyBurst` | Confettis au clic (depuis la souris) et/ou au lancement. | `count`, `speed`, `gravity`, `colorA/B`, `rainbow` |
| `JuicyShadow` | Ombre portée (copie sombre de l'image ou du texte) qui suit tout et s'éloigne au survol. | `offset`, `color`, `hoverLift` |

Astuces :
- Menu qui arrive bouton par bouton : `JuicyAppear` sur chaque bouton, `delay` 0, 0.08, 0.16…
- Bouton arcade : `JuicyHover` + `JuicyClick` + `JuicyShadow` (+ `JuicyBurst`).
- Score : `JuicyCounter` sur le texte ; le jeu écrit juste `"Score: " + valeur`, le component fait le reste.
- Sons : n'importe quel fichier de `Content/Audio` (vide = muet).

Les effets ne tournent qu'en jeu (Play / jeu packagé), pas en mode édition.

# manual-fr-qc.html — édition québécoise du manuel Fanfare (fr-CA)

Réécriture « voix québécoise de musicien » de `Y:\Antigravity\fanfare\docs\manual-fr.html`
(Fanfare Live), calibrée **saveur en assaisonnement, pas parodie** : le texte reste
parfaitement confortable pour un lecteur de France.

## Contenu du dossier

- `manual-fr-qc.html` — le manuel réécrit, autonome : ouvrir dans un navigateur
  (tous les assets sont copiés ici : `assets-readonly/`, `screenshots/fr/`, images).
- `VOICE-GUIDE.md` — règles de voix calibrées + exemples avant/après.
- Assets copiés depuis le docs Fanfare (lecture seule) pour la prévisualisation.

## Vérifications passées

- Structure HTML **identique** à l'original : seuls changent `lang="fr-CA"`, le
  `<title>`/metas, le placeholder du filtre de nav et 2 `aria-label` (traduction
  de restes anglais). Tous les tags, ids, classes, `src`, ancres et étiquettes
  d'interface (`<code>`, majuscules) sont inchangés.
- 33 sections dans le même ordre ; toutes les ancres internes résolues ;
  tous les assets locaux présents.
- UTF-8 sans BOM, zéro mojibake, zéro emoji.
- ~18 300 mots visibles (18 332 vs 18 331 dans l'original) — réécriture de voix,
  pas de coupe de contenu.
- Un seul sacre dans tout le manuel : « Ostie » (intro du chapitre 3,
  « plus de son »).

## Limites connues

- Les pop-ups de la carte interactive de la console (zones 1-15) viennent du
  fichier partagé `console-map-i18n.js` et restent en français standard.
- Les liens inter-pages (`index-fr.html`, `help.html`, `blog/`) pointent vers le
  site Fanfare principal : 404 dans ce dossier de prévisualisation, normal
  une fois le fichier déposé dans un vrai `docs/`.
- La source `Y:\Antigravity\fanfare\docs\manual-fr.html` n'a jamais été modifiée
  (lecture seule stricte).

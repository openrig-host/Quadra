# Guide de voix — manuel Fanfare, édition québécoise (fr-CA)

Réécriture de `docs/manual-fr.html` (Fanfare Live) avec une saveur québécoise
de musicien de l'Est du Canada — **en assaisonnement, pas en parodie** : le
texte doit rester parfaitement confortable pour un lecteur de France.
**Voix seulement** : chaque fait, nom de fonction, étiquette d'interface,
chemin, nombre, lien, image et structure HTML est inchangé par rapport à
l'original français.

## Règles de voix (calibrées)

1. **Tutoiement**, registre informel. Le « ne » tombé (*t'as, c'est pas,
   tu passeras pas*) est accepté : courant aussi dans le français informel
   de France.
2. **Marqueurs québécois avec parcimonie** : *là* (particule), *faque*,
   *astheure*, *tsé* (très rare) — maximum 1-2 par section, jamais dans les
   tableaux de référence. Pas de *pis*, pas de *icitte / pantoute*.
3. **Un seul sacre dans tout le manuel** : « Ostie » dans l'intro du chapitre
   d'urgence « plus de son » (le moment 23 h 30). Ailleurs : zéro.
4. **Vocabulaire de musicien partagé** entre francophonies utilisé librement
   (*show, gig, set, band, check de son, balance, retour, façade*) ; les mots
   spécifiquement québécois (*toune, job*) sont occasionnels — « morceau "
   reste le défaut.
5. **Les tableaux techniques et listes de paramètres restent quasi verbatim** :
   la saveur vit dans les intros, les encadrés (*blockquote*) et les apartés.
6. **Invariants techniques** : étiquettes d'interface en majuscules ou dans
   `<code>` (STOP, CRÉER & CHARGER MORCEAU, RAZ, XRUNS...), nombres, versions,
   chemins, URLs, ids de section, ancres et src d'images identiques à
   l'octet près.
7. **Humour sec de la source conservé** (grille-pain, bassiste, bonne chaise).

## Exemples (avant → après)

- « Rien ne sort et le batteur compte les mesures. » → « Ostie, ça sort plus
  rien et le batteur compte déjà les mesures. » (seul sacre du manuel)
- « Fanfare a été construit pour un seul boulot » → « Fanfare a été construit
  pour une seule job »
- « pendant le soundcheck » → « pendant le check de son »
- « Tu es prêt pour le concert en douze secondes. » → « T'es prêt pour le show
  en douze secondes. »
- « Alors il a construit Fanfare » → « Faque il a construit Fanfare »

## Limites connues

- Les pop-ups de la carte interactive de la console (zones 1-15) viennent du
  fichier partagé `console-map-i18n.js` et restent en français standard ; les
  chaînes de repli dans le HTML ont été localisées.
- Les liens inter-pages (`index-fr.html`, `help.html`, `blog/`) pointent vers le
  site Fanfare principal et retournent 404 dans ce dossier de prévisualisation
  autonome.

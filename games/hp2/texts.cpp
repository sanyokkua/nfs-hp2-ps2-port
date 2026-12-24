// SPDX-License-Identifier: MIT
#include "texts.h"
#include "menus.h"

#include <algorithm>

#include "game.h"
#include "settings.h"

constexpr u32 MANAGER = 0x31C1C8, SET_LANGUAGE = 0x21E0D0, UPDATE_ALL_TEXTS = 0x141648;

static const char *const WORDS[TEXT_COUNT][6] = {
    {"Exit", "Quitter", "Beenden", "Esci", "Salir", "Avsluta"},
    {"Cancel", "Annuler", "Abbrechen", "Annulla", "Cancelar", "Avbryt"},
    {"Close the game.", "Fermer le jeu.", "Das Spiel beenden.", "Chiudi il gioco.", "Cerrar el juego.", "Stäng spelet."},
    {"Leave the game?", "Quitter le jeu ?", "Das Spiel verlassen?", "Uscire dal gioco?", "¿Salir del juego?", "Lämna spelet?"},
    {"PRESS ENTER", "APPUYEZ SUR ENTRÉE", "EINGABETASTE DRÜCKEN", "PREMI INVIO", "PULSA INTRO", "TRYCK PÅ RETUR"},
    {"PRESS START", "APPUYEZ SUR START", "START DRÜCKEN", "PREMI START", "PULSA START", "TRYCK PÅ START"},
    {"Type the name. Enter keeps it, Esc does not.", "Tapez le nom. Entrée le garde, Échap non.", "Namen eingeben. Eingabetaste behält ihn, Esc nicht.",
     "Scrivi il nome. Invio lo conferma, Esc no.", "Escribe el nombre. Intro lo guarda, Esc no.", "Skriv namnet. Retur behåller det, Esc inte."},
    {"The name is set.", "Le nom est enregistré.", "Der Name ist eingestellt.", "Il nome è impostato.", "El nombre está puesto.", "Namnet är inställt."},
    {"The name was not changed.", "Le nom n'a pas changé.", "Der Name wurde nicht geändert.", "Il nome non è cambiato.", "El nombre no ha cambiado.",
     "Namnet ändrades inte."},
    {"Saved Game", "Partie sauvegardée", "Spielstand", "Partita salvata", "Partida guardada", "Sparat spel"},
    {"SAVED", "SAUVEGARDÉ", "GESPEICHERT", "SALVATO", "GUARDADO", "SPARAT"},
};
// The disc's texts that speak of a console's memory card or name a button where an icon can show it. 0x80 and 0x81 are Start's and Select's icons.
struct GameText {
    int id;
    const char *words[6];
};
static const GameText GAME_TEXTS[] = {
    {300350, {"Press \x81 to reset your car.", "Appuyez sur \x81 pour replacer votre voiture.", "\x81 dr\xC3\xBC" "cken, um den Wagen zur\xC3\xBC" "ckzusetzen.",
              "Premi \x81 per rimettere in pista l'auto.", "Pulsa \x81 para recolocar tu coche.", "Tryck p\xC3\xA5 \x81 f\xC3\xB6r att \xC3\xA5terst\xC3\xA4lla bilen."}},
    {940001, {"Press \x80 to enter this event.", "Appuyez sur \x80 pour participer.", "\x80 dr\xC3\xBC" "cken, um teilzunehmen.", "Premi \x80 per partecipare.",
              "Pulsa \x80 para participar.", "Tryck p\xC3\xA5 \x80 f\xC3\xB6r att delta."}},
    {800070, {"\x82 \x83 Choose", "\x82 \x83 Choisir", "\x82 \x83 W\xC3\xA4hlen", "\x82 \x83 Scegli", "\x82 \x83 Elegir", "\x82 \x83 V\xC3\xA4lj"}},
    {800071, {"\x86 Select", "\x86 Valider", "\x86 Best\xC3\xA4tigen", "\x86 Conferma", "\x86 Aceptar", "\x86 Bekr\xC3\xA4" "fta"}},
    {151011, {"There is not enough disk space to save the game. Try again?", "Espace disque insuffisant pour sauvegarder. Réessayer ?",
              "Zu wenig Speicherplatz zum Speichern. Noch einmal versuchen?", "Spazio su disco insufficiente per salvare. Riprovare?",
              "No hay espacio en el disco para guardar. ¿Reintentar?", "För lite diskutrymme för att spara. Försöka igen?"}},
    {151012, {"The game could not be saved.@Try again?", "La sauvegarde a échoué.@Réessayer ?", "Das Speichern ist fehlgeschlagen.@Noch einmal versuchen?",
              "Salvataggio non riuscito.@Riprovare?", "No se pudo guardar la partida.@¿Reintentar?", "Spelet kunde inte sparas.@Försöka igen?"}},
    {151018, {"The saved game could not be loaded.@Try again?", "Le chargement a échoué.@Réessayer ?", "Das Laden ist fehlgeschlagen.@Noch einmal versuchen?",
              "Caricamento non riuscito.@Riprovare?", "No se pudo cargar la partida.@¿Reintentar?", "Spelet kunde inte laddas.@Försöka igen?"}},
    {151024, {"The saved game could not be loaded.", "Le chargement a échoué.", "Das Laden ist fehlgeschlagen.", "Caricamento non riuscito.",
              "No se pudo cargar la partida.", "Spelet kunde inte laddas."}},
    {151022, {"Current settings will be replaced by those of the saved game. Continue?", "Les paramètres actuels seront remplacés par ceux de la sauvegarde. Continuer ?",
              "Die jetzigen Einstellungen werden durch die gespeicherten ersetzt. Fortfahren?", "Le impostazioni attuali saranno sostituite da quelle salvate. Continuare?",
              "Los ajustes actuales se cambiarán por los guardados. ¿Continuar?", "De nuvarande inställningarna ersätts av de sparade. Fortsätta?"}},
};
constexpr int TITLE_LINE = 10000, CARD_NAME = 150004;
constexpr u32 TITLE_ROOM = 64;

// UTF-8 to the game's Latin-1. A byte 0x80..0xBF that continues nothing is one of the icons and stays.
static std::string game_letters(const std::string &s)
{
    std::string out;
    for (size_t i = 0; i < s.size(); i++) {
        const u8 lead = (u8)s[i];
        out += lead == 0xC2 || lead == 0xC3 ? (char)((lead & 3) << 6 | ((u8)s[++i] & 0x3F)) : (char)lead;
    }
    return out;
}

int language_now()
{
    for (int i = 0; i < 6; i++)
        if (settings.language == LANGUAGES[i].key) return i;
    return 0;
}
std::string text(Text which) { return game_letters(WORDS[which][language_now()]); }

void language_choose(int language)
{
    settings.language = LANGUAGES[language].key;
    settings_save();
    if ((int)LW(MANAGER) != language) game::call(SET_LANGUAGE, MANAGER, (u32)language);
    exit_in_language();
}
void language_start()
{
    static bool done;
    if (!done && (int)LW(MANAGER) != language_now()) game::call(SET_LANGUAGE, MANAGER, (u32)language_now());
    done = true;
}

// ---- the port's words into a language's table as it is loaded ----
static u32 title_line, our_pool;
void title_text(Text which)
{
    if (!title_line || game::racing()) return;      // the title's table goes when a race is loaded
    const std::string line = text(which).substr(0, TITLE_ROOM - 1);
    copy_to_guest(title_line, line.c_str(), (u32)line.size() + 1);
    game::call(UPDATE_ALL_TEXTS);
}

// "Cross START": two icons for what is one key here. The strings only get shorter, so they stay where they are.
static void one_icon_for_one_key(u8 *pool, u32 size)
{
    static const u8 TWO[] = {0x86, ' ', 0x80};
    for (u8 *at = pool, *end = pool + size; (at = std::search(at, end, TWO, TWO + 3)) != end; at++) {
        u8 *last = std::find(at, end, 0);
        std::fill(std::copy(at + 3, last, at + 1), last, 0);
    }
}

void HOOK_Loader__15LanguageManagerP6bChunk(Ctx &c, void (*orig)(Ctx &))
{
    const game::Inside inside(c);
    const u32 table = c.r[5].w[0] + 8;
    orig(c);
    if (c.r[2].w[0] != 1) return;                   // not a language's
    const u32 language = LW(table + 72), hashes = LW(table + 76), ids = LW(table + 80), pool_size = LW(table + 84);
    const u32 by_hash = LW(table + 88), by_id = LW(table + 92), pool = LW(table + 96);
    if (language >= 6) return;
    one_icon_for_one_key(host(pool), pool_size);

    struct Ours { int id; std::string words; };
    std::vector<Ours> all = {{TITLE_LINE, std::string(TITLE_ROOM - 1, ' ')}, {CARD_NAME, game_letters(WORDS[SAVE_PROBLEM][language])}};
    for (const GameText &t : GAME_TEXTS) all.push_back({t.id, game_letters(t.words[language])});
    u32 size = 0;
    for (const Ours &t : all) size += (u32)t.words.size() + 1;
    // One block for every language after the other: the table of the one before is unloaded by now
    static u32 room;
    if (size > room) our_pool = game::allocate(room = size + 256);
    u32 at = our_pool;
    for (const Ours &t : all) {
        copy_to_guest(at, t.words.c_str(), (u32)t.words.size() + 1);
        for (u32 i = 0; i < ids; i++) {
            if ((int)LW(by_id + 8 * i) != t.id) continue;
            const u32 old = LW(by_id + 8 * i + 4);
            SW(by_id + 8 * i + 4, at - pool);       // the offsets wrap, so our block may lie anywhere
            for (u32 h = 0; h < hashes; h++)
                if (LW(by_hash + 8 * h + 4) == old) SW(by_hash + 8 * h + 4, at - pool);
        }
        at += (u32)t.words.size() + 1;
    }
    title_line = our_pool;
    const std::string line = game_letters(WORDS[PRESS_ENTER][language]).substr(0, TITLE_ROOM - 1);
    copy_to_guest(title_line, line.c_str(), (u32)line.size() + 1);
}

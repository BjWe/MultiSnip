#pragma once
#include <windows.h>
#include <string>
#include <vector>

// ---------------------------------------------------------------------------
// Drucken.
//
// Jede Beruehrung des Druckers laeuft in einem eigenen Arbeitsthread, nie im
// Oberflaechenthread: EnumPrinters, DeviceCapabilities, CreateDC und StartDoc
// fragen den Treiber und koennen bei einem abgemeldeten Netzwerkdrucker oder
// einem Geraet im Standby sekundenlang haengen. Genau daran friert andere
// Software ein.
//
// Die Threads laufen losgeloest und werden nie eingesammelt. Darum gibt es in
// diesem Modul keinen gemeinsamen Zustand, den ein haengender Thread beim
// Programmende noch anfassen koennte - jeder Auftrag traegt alles mit sich.
// Ergebnisse kommen als Fensternachricht:
//   wParam = Vorgangsnummer des Aufrufers, lParam = Zeiger, Besitz geht ueber.
// Kommt die Nachricht nicht an (Fenster schon zu), gibt der Thread sie selbst
// wieder frei.
// ---------------------------------------------------------------------------

struct PaperForm {
    WORD id = 0;                      // DMPAPER_*; 0 = Vorgabe des Treibers
    std::wstring name;
    int tenthMmW = 0, tenthMmH = 0;   // Blattmass in 1/10 mm (0 = unbekannt)
};

struct PrinterList {
    std::vector<std::wstring> names;
    std::wstring defaultName;
};

struct PrinterCaps {
    std::wstring printer;
    std::vector<PaperForm> forms;
    WORD defPaper = 0;                // Vorgabe aus dem Treiber (0 = unbekannt)
    short defOrient = DMORIENT_PORTRAIT;
    bool ok = false;
    DWORD err = 0;
};

// Fit passt ein, Original rechnet 1 px = 1/96 Zoll, Factor nimmt den Faktor
// aus percent. Nur Factor darf ueber die Seite hinauslaufen: dort hat der
// Benutzer eine Zahl genannt, die nicht heimlich verbogen werden soll.
enum class PrintScale { Fit = 0, Original = 1, Factor = 2 };
// Auto dreht das Bild, wenn es dann groesser auf die Seite passt. Das ist
// zuverlaessiger als dmOrientation, das manche Etikettendrucker ignorieren.
enum class PrintOrient { Auto = 0, Portrait = 1, Landscape = 2 };
enum class PrintAlignH { Left = 0, Center = 1, Right = 2 };
enum class PrintAlignV { Top = 0, Middle = 1, Bottom = 2 };

struct PrintOptions {
    std::wstring printer;
    WORD paper = 0;                   // 0 = Papier des Treibers nicht anfassen
    PrintScale scale = PrintScale::Fit;
    int percent = 100;                // nur bei PrintScale::Factor
    PrintOrient orient = PrintOrient::Auto;
    PrintAlignH alignH = PrintAlignH::Center;
    PrintAlignV alignV = PrintAlignV::Middle;
    int copies = 1;
    std::wstring docName;             // Name im Druckerspooler
};

struct PrintResult {
    bool ok = false;
    DWORD err = 0;
    int pages = 0;                    // tatsaechlich gedruckte Seiten
    std::wstring printer;
};

// Wohin das Bild auf der Seite kommt. Masse in Geraetepunkten des Druckers,
// bezogen auf den bedruckbaren Bereich.
struct PrintPlacement {
    bool rotate = false;              // Bild um 90 Grad drehen, damit es besser passt
    int x = 0, y = 0, w = 0, h = 0;
    bool clipped = false;             // laeuft ueber die Seite hinaus
    double factor = 1.0;              // wirksamer Faktor, 1.0 = Originalgroesse
};
// Dieselbe Rechnung fuer den Druck und fuer die Vorschau - zwei Rechnungen
// wuerden irgendwann auseinanderlaufen.
//
// Die Einheit von pageW/pageH ist frei, dpiX/dpiY muessen nur dazu passen: der
// Druck gibt Geraetepunkte und die Aufloesung des Druckers, die Vorschau 1/100
// mm und 2540. imgW/imgH sind immer Bildpunkte zu 1/96 Zoll.
PrintPlacement Print_Plan(int imgW, int imgH, int pageW, int pageH, int dpiX, int dpiY,
                          const PrintOptions& o);

void Print_QueryPrinters(HWND notify, UINT msg, WPARAM tag);                            // -> PrinterList*
void Print_QueryCaps(const std::wstring& printer, HWND notify, UINT msg, WPARAM tag);   // -> PrinterCaps*
// Uebernimmt die Bitmaps und gibt sie frei, auch wenn der Druck scheitert.
void Print_Start(std::vector<HBITMAP> pages, const PrintOptions& o,
                 HWND notify, UINT msg, WPARAM tag);                                    // -> PrintResult*

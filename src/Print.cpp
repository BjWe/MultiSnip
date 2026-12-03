#include "Print.h"
#include "Image.h"
#include <winspool.h>
#include <thread>
#include <algorithm>
#include <memory>

// ---------------------------------------------------------------------------
// Alles hier laeuft im Arbeitsthread. Der Hauptthread ruft nur die drei
// Print_*-Funktionen auf, die sofort zurueckkehren.
// ---------------------------------------------------------------------------

namespace {

// Ergebnis abliefern. Kommt es nicht an, gehoert es wieder uns.
template <class T>
void Deliver(HWND notify, UINT msg, WPARAM tag, T* payload)
{
    if (!notify || !IsWindow(notify) || !PostMessageW(notify, msg, tag, (LPARAM)payload)) delete payload;
}

// Startet die Arbeit losgeloest. Kein gemeinsamer Zustand: scheitert das
// Anlegen des Threads, liefern wir das leere Ergebnis sofort ab, damit der
// Aufrufer nicht ewig auf eine Nachricht wartet, die nie kommt.
template <class Fn>
void Detach(Fn fn)
{
    // Bewusst eine Kopie an den Thread: schlaegt das Anlegen fehl, brauchen wir
    // fn im Notfallpfad noch.
    try { std::thread(fn).detach(); }
    catch (...) { fn(); }                       // im Notfall lieber blockieren als haengen lassen
}

// ----------------------------------------------------------- Druckerliste

PrinterList* CollectPrinters()
{
    auto* L = new PrinterList();
    // Ebene 4 liefert nur Namen und beruehrt den Treiber nicht - das ist der
    // schnelle Teil. Teuer wird erst die Abfrage eines einzelnen Druckers.
    DWORD needed = 0, count = 0;
    const DWORD flags = PRINTER_ENUM_LOCAL | PRINTER_ENUM_CONNECTIONS;
    EnumPrintersW(flags, nullptr, 4, nullptr, 0, &needed, &count);
    if (needed) {
        std::vector<BYTE> buf(needed);
        if (EnumPrintersW(flags, nullptr, 4, buf.data(), needed, &needed, &count)) {
            auto* p = (PRINTER_INFO_4W*)buf.data();
            for (DWORD i = 0; i < count; i++)
                if (p[i].pPrinterName && *p[i].pPrinterName) L->names.push_back(p[i].pPrinterName);
        }
    }
    std::sort(L->names.begin(), L->names.end(),
        [](const std::wstring& a, const std::wstring& b) { return _wcsicmp(a.c_str(), b.c_str()) < 0; });

    wchar_t def[512]{};
    DWORD n = 512;
    if (GetDefaultPrinterW(def, &n)) L->defaultName = def;
    return L;
}

// ------------------------------------------------------- Papierformate

// Standard-DEVMODE des Druckers holen (fuer Vorgabe-Papier und -Ausrichtung).
bool DefaultDevMode(const std::wstring& printer, std::vector<BYTE>& buf)
{
    HANDLE hp = nullptr;
    PRINTER_DEFAULTSW pd{};
    pd.DesiredAccess = PRINTER_ACCESS_USE;
    if (!OpenPrinterW((LPWSTR)printer.c_str(), &hp, &pd)) return false;
    bool ok = false;
    LONG need = DocumentPropertiesW(nullptr, hp, (LPWSTR)printer.c_str(), nullptr, nullptr, 0);
    if (need > 0) {
        buf.assign((size_t)need, 0);
        ok = DocumentPropertiesW(nullptr, hp, (LPWSTR)printer.c_str(),
            (LPDEVMODEW)buf.data(), nullptr, DM_OUT_BUFFER) == IDOK;
    }
    ClosePrinter(hp);
    if (!ok) buf.clear();
    return ok;
}

PrinterCaps* CollectCaps(std::wstring printer)
{
    auto* c = new PrinterCaps();
    c->printer = printer;
    const wchar_t* dev = printer.c_str();

    int nNames = DeviceCapabilitiesW(dev, nullptr, DC_PAPERNAMES, nullptr, nullptr);
    if (nNames <= 0) {
        c->err = GetLastError();
        // Manche Treiber melden keine Formulare. Dann bleibt die Liste leer und
        // der Aufrufer druckt mit der Vorgabe des Treibers.
        nNames = 0;
    }
    std::vector<wchar_t> names;
    std::vector<WORD> ids;
    std::vector<POINT> sizes;
    if (nNames > 0) {
        names.assign((size_t)nNames * 64, 0);
        if (DeviceCapabilitiesW(dev, nullptr, DC_PAPERNAMES, names.data(), nullptr) != nNames) names.clear();
        int nIds = DeviceCapabilitiesW(dev, nullptr, DC_PAPERS, nullptr, nullptr);
        if (nIds == nNames) {
            ids.assign((size_t)nIds, 0);
            if (DeviceCapabilitiesW(dev, nullptr, DC_PAPERS, (LPWSTR)ids.data(), nullptr) != nIds) ids.clear();
        }
        int nSz = DeviceCapabilitiesW(dev, nullptr, DC_PAPERSIZE, nullptr, nullptr);
        if (nSz == nNames) {
            sizes.assign((size_t)nSz, POINT{});
            if (DeviceCapabilitiesW(dev, nullptr, DC_PAPERSIZE, (LPWSTR)sizes.data(), nullptr) != nSz) sizes.clear();
        }
    }
    if (!names.empty()) {
        for (int i = 0; i < nNames; i++) {
            PaperForm f;
            // Die Namen stehen in Faechern zu 64 Zeichen und sind nicht
            // zwingend nullterminiert.
            const wchar_t* p = names.data() + (size_t)i * 64;
            size_t len = 0;
            while (len < 64 && p[len]) len++;
            f.name.assign(p, len);
            if (f.name.empty()) continue;
            if (!ids.empty()) f.id = ids[(size_t)i];
            if (!sizes.empty()) { f.tenthMmW = (int)sizes[(size_t)i].x; f.tenthMmH = (int)sizes[(size_t)i].y; }
            c->forms.push_back(std::move(f));
        }
    }

    std::vector<BYTE> dmBuf;
    if (DefaultDevMode(printer, dmBuf) && dmBuf.size() >= sizeof(DEVMODEW)) {
        auto* dm = (LPDEVMODEW)dmBuf.data();
        if (dm->dmFields & DM_PAPERSIZE) c->defPaper = dm->dmPaperSize;
        if (dm->dmFields & DM_ORIENTATION) c->defOrient = dm->dmOrientation;
    }
    c->ok = true;
    return c;
}

// ------------------------------------------------------------- Drucken

// Seite als 32-bpp-Block von unten nach oben (so erwartet es StretchDIBits).
bool PageBits(HBITMAP bmp, int& w, int& h, std::vector<DWORD>& px, BITMAPINFO& bi)
{
    BITMAP bm{};
    if (!GetObjectW(bmp, sizeof(bm), &bm) || bm.bmWidth <= 0 || bm.bmHeight <= 0) return false;
    w = bm.bmWidth;
    h = bm.bmHeight;
    bi = BITMAPINFO{};
    bi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bi.bmiHeader.biWidth = w;
    bi.bmiHeader.biHeight = h;                  // positiv = bottom-up
    bi.bmiHeader.biPlanes = 1;
    bi.bmiHeader.biBitCount = 32;
    bi.bmiHeader.biCompression = BI_RGB;
    px.assign((size_t)w * h, 0);
    HDC dc = CreateCompatibleDC(nullptr);
    if (!dc) return false;
    int got = GetDIBits(dc, bmp, 0, (UINT)h, px.data(), &bi, DIB_RGB_COLORS);
    DeleteDC(dc);
    return got == h;
}

} // namespace

PrintPlacement Print_Plan(int imgW, int imgH, int pageW, int pageH, int dpiX, int dpiY,
                          const PrintOptions& o)
{
    PrintPlacement p;
    if (imgW <= 0 || imgH <= 0 || pageW <= 0 || pageH <= 0) return p;
    dpiX = std::max(1, dpiX);
    dpiY = std::max(1, dpiY);

    // Passt das Bild gedreht besser auf die Seite? Dann drehen wir das Bild,
    // nicht die Seite - das koennen auch Etikettendrucker, die dmOrientation
    // ignorieren. Bei fester Ausrichtung bleibt das Bild, wie es ist.
    int w = imgW, h = imgH;
    if (o.orient == PrintOrient::Auto) {
        double s0 = std::min((double)pageW / imgW, (double)pageH / imgH);
        double s1 = std::min((double)pageW / imgH, (double)pageH / imgW);
        if (s1 > s0 * 1.0001) { p.rotate = true; w = imgH; h = imgW; }
    }

    const double ux = (double)dpiX / 96.0;      // ein Bildpunkt in Seiteneinheiten
    const double uy = (double)dpiY / 96.0;
    double sx, sy;
    if (o.scale == PrintScale::Original) {
        // 1 Bildpunkt = 1/96 Zoll, aber nie groesser als die Seite: ohne eine
        // genannte Zahl ist verkleinert besser als halb abgeschnitten.
        sx = ux;
        sy = uy;
        double over = std::max((w * sx) / pageW, (h * sy) / pageH);
        if (over > 1.0) { sx /= over; sy /= over; }
    }
    else if (o.scale == PrintScale::Factor) {
        // Hier hat der Benutzer eine Zahl genannt. Die gilt, auch wenn es ueber
        // den Rand geht - das meldet clipped, und die Vorschau zeigt es.
        double f = std::max(1, std::min(1000, o.percent)) / 100.0;
        sx = ux * f;
        sy = uy * f;
    }
    else {
        sx = sy = std::min((double)pageW / w, (double)pageH / h);
    }
    p.w = std::max(1, (int)(w * sx + 0.5));
    p.h = std::max(1, (int)(h * sy + 0.5));
    p.factor = sx / ux;

    switch (o.alignH) {
    case PrintAlignH::Left:   p.x = 0; break;
    case PrintAlignH::Right:  p.x = pageW - p.w; break;
    default:                  p.x = (pageW - p.w) / 2; break;
    }
    switch (o.alignV) {
    case PrintAlignV::Top:    p.y = 0; break;
    case PrintAlignV::Bottom: p.y = pageH - p.h; break;
    default:                  p.y = (pageH - p.h) / 2; break;
    }
    p.clipped = p.w > pageW || p.h > pageH;
    return p;
}

namespace {

struct Job {
    std::vector<HBITMAP> pages;
    PrintOptions o;
    HWND notify;
    UINT msg;
    WPARAM tag;
};

void RunJob(std::shared_ptr<Job> j)
{
    auto* res = new PrintResult();
    res->printer = j->o.printer;

    std::vector<BYTE> dmBuf;
    LPDEVMODEW dm = nullptr;
    HANDLE hp = nullptr;
    PRINTER_DEFAULTSW pd{};
    pd.DesiredAccess = PRINTER_ACCESS_USE;
    if (OpenPrinterW((LPWSTR)j->o.printer.c_str(), &hp, &pd)) {
        LONG need = DocumentPropertiesW(nullptr, hp, (LPWSTR)j->o.printer.c_str(), nullptr, nullptr, 0);
        if (need > 0) {
            dmBuf.assign((size_t)need, 0);
            if (DocumentPropertiesW(nullptr, hp, (LPWSTR)j->o.printer.c_str(),
                (LPDEVMODEW)dmBuf.data(), nullptr, DM_OUT_BUFFER) == IDOK) {
                dm = (LPDEVMODEW)dmBuf.data();
            }
        }
    }
    if (dm) {
        if (j->o.paper) { dm->dmPaperSize = j->o.paper; dm->dmFields |= DM_PAPERSIZE; }
        if (j->o.orient != PrintOrient::Auto) {
            dm->dmOrientation = j->o.orient == PrintOrient::Landscape ? DMORIENT_LANDSCAPE : DMORIENT_PORTRAIT;
            dm->dmFields |= DM_ORIENTATION;
        }
        // Kopien machen wir selbst, damit sie auch bei Treibern ankommen, die
        // dmCopies ignorieren. Also hier ausdruecklich auf eine stellen.
        dm->dmCopies = 1;
        dm->dmFields |= DM_COPIES;
        if (hp) DocumentPropertiesW(nullptr, hp, (LPWSTR)j->o.printer.c_str(),
            dm, dm, DM_IN_BUFFER | DM_OUT_BUFFER);      // vom Treiber geradeziehen lassen
    }

    HDC dc = CreateDCW(nullptr, j->o.printer.c_str(), nullptr, dm);
    if (hp) ClosePrinter(hp);
    if (!dc) {
        res->err = GetLastError();
        if (!res->err) res->err = ERROR_INVALID_PRINTER_NAME;
    }
    else {
        const int pw = GetDeviceCaps(dc, HORZRES), ph = GetDeviceCaps(dc, VERTRES);
        const int dpiX = std::max(1, GetDeviceCaps(dc, LOGPIXELSX));
        const int dpiY = std::max(1, GetDeviceCaps(dc, LOGPIXELSY));

        DOCINFOW di{};
        di.cbSize = sizeof(di);
        std::wstring doc = j->o.docName.empty() ? L"MultiSnip" : j->o.docName;
        di.lpszDocName = doc.c_str();

        if (pw <= 0 || ph <= 0) {
            res->err = ERROR_INVALID_PARAMETER;
        }
        else if (StartDocW(dc, &di) <= 0) {
            res->err = GetLastError();
        }
        else {
            bool failed = false;
            DWORD ferr = 0;                     // Fehler sofort sichern: DeleteObject setzt ihn zurueck
            int copies = std::max(1, std::min(999, j->o.copies));
            for (int c = 0; c < copies && !failed; c++) {
                for (HBITMAP page : j->pages) {
                    int w = 0, h = 0;
                    std::vector<DWORD> px;
                    BITMAPINFO bi{};
                    if (!PageBits(page, w, h, px, bi)) continue;

                    PrintPlacement pl = Print_Plan(w, h, pw, ph, dpiX, dpiY, j->o);
                    HBITMAP tmp = nullptr;
                    if (pl.rotate) {
                        // In eigene Puffer lesen: schlaegt es fehl, muessen die
                        // ungedrehten Daten unversehrt bleiben.
                        tmp = Image_Rotate90(page, w, h, true);
                        int rw = 0, rh = 0;
                        std::vector<DWORD> rpx;
                        BITMAPINFO rbi{};
                        if (tmp && PageBits(tmp, rw, rh, rpx, rbi)) {
                            w = rw; h = rh; px.swap(rpx); bi = rbi;
                        }
                        else if (tmp) {
                            // Drehen misslungen: ungedreht drucken, dann aber
                            // auch mit der Platzierung fuer ungedreht.
                            DeleteObject(tmp);
                            tmp = nullptr;
                            PrintOptions up = j->o;
                            up.orient = PrintOrient::Portrait;
                            pl = Print_Plan(w, h, pw, ph, dpiX, dpiY, up);
                        }
                    }

                    if (StartPage(dc) <= 0) {
                        failed = true; ferr = GetLastError();
                        if (tmp) DeleteObject(tmp);
                        break;
                    }
                    // Kein Glaetten: Strichcodes auf Etiketten bleiben so
                    // scharf, statt zu grauem Matsch zu verlaufen.
                    SetStretchBltMode(dc, COLORONCOLOR);
                    StretchDIBits(dc, pl.x, pl.y, pl.w, pl.h, 0, 0, w, h, px.data(), &bi, DIB_RGB_COLORS, SRCCOPY);
                    if (tmp) DeleteObject(tmp);
                    if (EndPage(dc) <= 0) { failed = true; ferr = GetLastError(); break; }
                    res->pages++;
                }
            }
            if (failed) {
                res->err = ferr ? ferr : (DWORD)ERROR_PRINT_CANCELLED;
                AbortDoc(dc);
            }
            else if (EndDoc(dc) <= 0) {
                res->err = GetLastError();
            }
            else res->ok = true;
        }
        DeleteDC(dc);
    }

    for (HBITMAP b : j->pages) DeleteObject(b);
    j->pages.clear();
    if (!res->ok && res->err == 0) res->err = ERROR_GEN_FAILURE;
    Deliver(j->notify, j->msg, j->tag, res);
}

} // namespace

void Print_QueryPrinters(HWND notify, UINT msg, WPARAM tag)
{
    Detach([notify, msg, tag] { Deliver(notify, msg, tag, CollectPrinters()); });
}

void Print_QueryCaps(const std::wstring& printer, HWND notify, UINT msg, WPARAM tag)
{
    std::wstring name = printer;
    Detach([name, notify, msg, tag] { Deliver(notify, msg, tag, CollectCaps(name)); });
}

void Print_Start(std::vector<HBITMAP> pages, const PrintOptions& o, HWND notify, UINT msg, WPARAM tag)
{
    auto j = std::make_shared<Job>();
    j->pages = std::move(pages);
    j->o = o;
    j->notify = notify;
    j->msg = msg;
    j->tag = tag;
    Detach([j] { RunJob(j); });
}

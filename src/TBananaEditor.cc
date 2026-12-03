#include "TBananaEditor.hh"

#include <TCutG.h>

#include <cstring>
#include <filesystem>
#include <memory>

namespace
{
struct HistogramViewRange
{
    bool valid = false;
    double xmin = 0.0;
    double xmax = 0.0;
    double ymin = 0.0;
    double ymax = 0.0;
};

HistogramViewRange gLastHistogramViewRange;

bool AxisContainsRange(const TAxis *axis, double min, double max)
{
    return axis && min < max && min >= axis->GetXmin() && max <= axis->GetXmax();
}

int WriteGraphAsCutG(const TGraph *graph)
{
    // The named TCutG constructor registers the new cut in
    // gROOT->GetListOfSpecials() and deletes an object with the same name. If
    // graph is an existing cut loaded by SaveToFile(), that would delete the
    // object we are currently reading. Construct anonymously and assign the
    // name afterwards to keep this temporary conversion out of that registry.
    TCutG cut;
    cut.SetName(graph->GetName());
    cut.Set(graph->GetN());
    cut.SetTitle(graph->GetTitle());
    cut.SetLineColor(graph->GetLineColor());
    cut.SetLineStyle(graph->GetLineStyle());
    cut.SetLineWidth(graph->GetLineWidth());
    cut.SetFillColor(graph->GetFillColor());
    cut.SetFillStyle(graph->GetFillStyle());
    cut.SetMarkerColor(graph->GetMarkerColor());
    cut.SetMarkerStyle(graph->GetMarkerStyle());
    cut.SetMarkerSize(graph->GetMarkerSize());

    for (int i = 0; i < graph->GetN(); ++i)
    {
        double x = 0.0;
        double y = 0.0;
        graph->GetPoint(i, x, y);
        cut.SetPoint(i, x, y);
    }

    return cut.Write(nullptr, TObject::kWriteDelete);
}

int WriteBananaObject(const TGraph &graph)
{
    // A TCutG is already in the on-disk representation we need. In particular,
    // do not feed a loaded TCutG through WriteGraphAsCutG(): TCutG also derives
    // from TGraph and creating a second named cut would delete the first one
    // from ROOT's global cut registry.
    if (const auto *cut = dynamic_cast<const TCutG *>(&graph))
        return cut->Write(nullptr, TObject::kWriteDelete);
    return WriteGraphAsCutG(&graph);
}

std::vector<std::pair<double, double>> BananaPoints(const TGraph &graph)
{
    std::vector<std::pair<double, double>> points;
    points.reserve(graph.GetN());
    for (int i = 0; i < graph.GetN(); ++i)
        points.emplace_back(graph.GetX()[i], graph.GetY()[i]);
    return points;
}

bool BananaChanged(const TGraph &graph, const TList &original)
{
    const auto *previous = static_cast<const TGraph *>(original.FindObject(graph.GetName()));
    return !previous || BananaPoints(graph) != BananaPoints(*previous);
}
} // namespace

ClassImpQ(TBananaEditor)

    TBananaEditor::TBananaEditor(const char *colName)
    : TObject(), fEcan(nullptr), fCanvas(nullptr), fMain(nullptr), fCollectionName(colName), hframe0(nullptr),
      hframe1(nullptr), fBtnNewBanana(nullptr), fBtnEditBanana(nullptr), fBtnDeleteBanana(nullptr),
      fBtnCancel(nullptr), fBtnOK(nullptr), fBtnExit(nullptr), fBtnSave(nullptr), fDefaultBananaNameEntry(nullptr),
      fStatusBar(nullptr), fHist(nullptr), fGraph(nullptr), fBananaList(nullptr), fBananaListTemp(nullptr),
      fOwnsBananaList(false), selectedPoint(-1), fID(0), fBananaEditStatus(kNothing), fClosing(false)
{
}

void TBananaEditor::PrintKeyboardShortcuts()
{
    std::cout << "--------------------------\n";
    std::cout << "Keyboard Function Summary:\n"
              << "'d': Move histogram view to the right.\n"
              << "'a': Move histogram view to the left.\n"
              << "'r': Reset histogram view to original.\n"
              << "'w': Scale up the y-axis of the histogram.\n"
              << "'s': Scale down the y-axis of the histogram.\n"
              << "'e': Zoom in on the x-axis of the histogram.\n"
              << "'q': Zoom out on the x-axis of the histogram.\n"
              << "'x': Scale up the x-axis of the histogram.\n"
              << "'z': Scale down the x-axis of the histogram.\n"
              << "'m': Modify bananas if no current edit operation is ongoing.\n"
              << "'b': Add new banana if no current edit operation is ongoing.\n"
              << "'l': change log/lin scale for Z axis.\n";
}

void TBananaEditor::KeyInteract(Int_t event, Int_t px, Int_t /*py*/, TObject * /*selected*/)
{
    if (event != kKeyPress)
    {
        return;
    }

    TH1 *histo = nullptr;
    TIter next(gPad->GetListOfPrimitives());
    TObject *obj;
    while ((obj = next()))
    {
        histo = dynamic_cast<TH1 *>(obj);
        if (histo)
            break;
    }

    if (!histo)
    {
        return;
    }

    double xmax, xmin, ymin, ymax;
    switch (px)
    {
    case 'd': // MOVE LEFT
    {
        xmax = gPad->GetUxmax();
        xmin = gPad->GetUxmin();
        histo->GetXaxis()->SetRangeUser(xmin + (xmax - xmin) / 4, xmax + (xmax - xmin) / 4);
        break;
    }
    case 'a': // MOVE RIGHT
    {
        xmax = gPad->GetUxmax();
        xmin = gPad->GetUxmin();
        histo->GetXaxis()->SetRangeUser(xmin - (xmax - xmin) / 4, xmax - (xmax - xmin) / 4);
        break;
    }
    case 'r': // RESET
    {
        histo->GetXaxis()->UnZoom(); // SetRangeUser(0,maxX);
        histo->GetYaxis()->UnZoom(); // SetRangeUser(0,maxY);
        break;
    }
    case 'w': // SCALE UP
    {

        ymax = gPad->GetUymax();
        ymin = gPad->GetUymin();
        histo->GetYaxis()->SetRangeUser(ymin + (ymax - ymin) / 4, ymax + (ymax - ymin) / 4);
        break;
    }
    case 's': // SCALE DOWN
    {
        ymax = gPad->GetUymax();
        ymin = gPad->GetUymin();
        histo->GetYaxis()->SetRangeUser(ymin - (ymax - ymin) / 4, ymax - (ymax - ymin) / 4);
        break;
    }
    case 'e': // X axis  ZOOM
    {
        xmax = gPad->GetUxmax() * 0.95;
        xmin = gPad->GetUxmin() * 1.05;

        histo->GetXaxis()->SetRangeUser(xmin, xmax);
        break;
    }
    case 'q': // X axis  UNZOOM
    {
        xmax = gPad->GetUxmax() * 1.05;
        xmin = gPad->GetUxmin() * 0.95;

        histo->GetXaxis()->SetRangeUser(xmin, xmax);
        break;
    }
    case 'x': // SCALE UP
    {
        ymax = gPad->GetUymax() * 0.95;
        ymin = gPad->GetUymin() * 1.05;
        histo->GetYaxis()->SetRangeUser(ymin, ymax);
        break;
    }
    case 'z': // SCALE DOWN
    {
        ymax = gPad->GetUymax() * 1.05;
        ymin = gPad->GetUymin() * 0.95;

        histo->GetYaxis()->SetRangeUser(ymin, ymax);
        break;
    }
    case 'm': // modify bananas
    {

        if (fBananaEditStatus == kNothing)
        {
            DoEditBanana();
        }
        break;
    }
    case 'b': // add new banana
    {

        if (fBananaEditStatus == kNothing)
        {
            AddNewBanana();
        }
        break;
    }
    case 'l': // add new banana
    {
        gPad->SetLogz(!gPad->GetLogz());
        break;
    }
    case '\n': // ok action
    {

        if (fBananaEditStatus == kAddBanana2D || fBananaEditStatus == kEditBanana2D ||
            fBananaEditStatus == kAddBanana1D || fBananaEditStatus == kEditBanana1D)
        {
            OkAction();
        }
        break;
    }
    default:
        return;
    };

    gPad->Modified();
    gPad->Update();
}

void TBananaEditor::DrawDefaultCanvas()
{
    fCanvas->SetFillColor(TColor::GetColor("#F5F5F0")); // Warm off-white to complement green palette

    // Set a modern color palette that matches the professional theme
    gStyle->SetPalette(kAvocado); // Green-based palette

    if (fHist->InheritsFrom(TH2::Class()))
    {
        TH2 *h = (TH2 *)fHist;
        fCanvas->cd();

        TAxis *xaxis = h->GetXaxis();
        TAxis *yaxis = h->GetYaxis();
        xaxis->UnZoom();
        yaxis->UnZoom();

        if (gLastHistogramViewRange.valid &&
            AxisContainsRange(xaxis, gLastHistogramViewRange.xmin, gLastHistogramViewRange.xmax) &&
            AxisContainsRange(yaxis, gLastHistogramViewRange.ymin, gLastHistogramViewRange.ymax))
        {
            xaxis->SetRangeUser(gLastHistogramViewRange.xmin, gLastHistogramViewRange.xmax);
            yaxis->SetRangeUser(gLastHistogramViewRange.ymin, gLastHistogramViewRange.ymax);
        }

        h->Draw("COLZ0");
    }
    else
    {
        fCanvas->cd();
        fHist->Draw();
    }
    fHist->SetStats(kFALSE);
    fCanvas->Update();
    fCanvas->GetFrame()->SetFillColor(TColor::GetColor("#FAFAF5")); // Light cream frame
    fCanvas->GetFrame()->SetBorderSize(6);                          // Thinner, modern border
    fCanvas->Modified();
    fCanvas->Update();
    // this thing disables movement of a histogram frame once clicked and dragged
    gPad->GetFrame()->SetBit(TBox::kCannotMove);
    DrawAllBananas();
}

bool TBananaEditor::SaveToFile(const std::string &savefile)
{
    TDirectory::TContext directoryContext;
    auto bananas = std::make_unique<TList>();
    bananas->SetOwner();
    decltype(fSavedBananas) savedBananas;

    std::error_code error;
    const bool exists = std::filesystem::exists(savefile, error);
    if (savefile.empty() || error)
    {
        std::cerr << "Cannot access banana file: " << savefile << '\n';
        return false;
    }
    if (exists)
    {
        std::unique_ptr<TFile> inputFile(TFile::Open(savefile.c_str(), "READ"));
        if (!inputFile || inputFile->IsZombie() || inputFile->TestBit(TFile::kRecovered))
        {
            std::cerr << "Cannot safely read banana file: " << savefile << '\n';
            return false;
        }
        TIter next(inputFile->GetListOfKeys());
        while (auto *key = static_cast<TKey *>(next()))
        {
            if (inputFile->GetKey(key->GetName()) != key)
                continue;
            auto *type = TClass::GetClass(key->GetClassName());
            if (!type || !type->InheritsFrom(TGraph::Class()))
                continue;

            std::unique_ptr<TObject> object(key->ReadObj());
            auto *graph = dynamic_cast<TGraph *>(object.get());
            if (!graph)
            {
                std::cerr << "Cannot read banana " << key->GetName() << " from " << savefile << '\n';
                return false;
            }
            graph->SetName(key->GetName());
            savedBananas.emplace(key->GetName(), BananaPoints(*graph));
            bananas->Add(object.release());
        }
    }
    fSaveFileName = savefile;
    fSavedBananas = std::move(savedBananas);
    bananas->SetOwner(false);
    fBananaList = bananas.release();
    fOwnsBananaList = true;
    fBananaListTemp = (TList *)fBananaList->Clone("fBananaListTemp");
    return true;
}

void TBananaEditor::SetDefaultBananaName(const char *name)
{
    SetDefaultBananaName(name ? std::string(name) : std::string());
}

void TBananaEditor::SetDefaultBananaName(const std::string &name)
{
    fDefaultBananaNamePrefix = name;
    if (fDefaultBananaNameEntry)
    {
        fDefaultBananaNameEntry->SetText(fDefaultBananaNamePrefix.c_str());
    }
}

void TBananaEditor::CancelAction()
{
    if ((fBananaEditStatus == kAddBanana2D) || (fBananaEditStatus == kEditBanana2D))
    {
        fCanvas->Disconnect("ProcessedEvent(Int_t,Int_t,Int_t,TObject*)", this,
                            "EditBanana(Int_t,Int_t,Int_t,TObject*)");
        fCanvas->Disconnect("ProcessedEvent(Int_t,Int_t,Int_t,TObject*)", this,
                            "Make2DBanana(Int_t,Int_t,Int_t,TObject*)");
    }
    if ((fBananaEditStatus == kAddBanana1D) || (fBananaEditStatus == kEditBanana1D))
    {
        fCanvas->Disconnect("Highlighted(TVirtualPad*, TObject*, Int_t, Int_t)", this,
                            "ListedForHighlightPoint(TVirtualPad*, TObject*, Int_t, Int_t)");
        fCanvas->Disconnect("ProcessedEvent(Int_t,Int_t,Int_t,TObject*)", this,
                            "EditBanana(Int_t,Int_t,Int_t,TObject*)");
    }

    // fBananaListTemp contains independent clones of the confirmed bananas as
    // well as a newly-created, unfinished graph. Deleting only the list leaves
    // those objects in the embedded canvas primitive list, so ROOT can redraw
    // the cancelled graph later (and may choose a new default canvas if no pad
    // is current). Detach and destroy every temporary graph before restoring
    // the confirmed state.
    fCanvas->cd();
    TList *primitives = fCanvas->GetListOfPrimitives();
    fGraph           = nullptr;
    TIter nextTemporary(fBananaListTemp);
    while (TObject *object = nextTemporary())
    {
        if (primitives)
        {
            while (primitives->Remove(object))
            {
            }
        }
        delete object;
    }
    fBananaListTemp->Clear("nodelete");
    delete fBananaListTemp;
    DeleteDiscardedBananas();
    fBananaListTemp = (TList *)fBananaList->Clone("fBananaListTemp");

    fBananaEditStatus = kNothing;
    fCanvas->SetEditable(true);
    DrawAllBananas(); // refresh all bananas
    fCanvas->Modified();
    fCanvas->Update();
    fMain->HideFrame(hframe0);

    fBtnNewBanana->SetState(kButtonUp);
    fBtnEditBanana->SetState(kButtonUp);
    // if (IsEdited())
    // fBtnSave->SetState(kButtonUp);
    fBtnExit->SetState(kButtonUp);
}

void TBananaEditor::OkAction()
{
    // disconnect slots, check if >=3 points are present and add point to close the loop if necessary
    if ((fBananaEditStatus == kAddBanana2D) || (fBananaEditStatus == kEditBanana2D))
    {
        // Validate the changed polygons. A file can also contain legacy graphs.
        TIter _next(fBananaListTemp);
        while (TObject *obj = _next())
        {
            fGraph = (TGraph *)obj;
            if (BananaChanged(*fGraph, *fBananaList) && fGraph->GetN() < 3)
            {
                cout << "***TBananaEditor::OkAction()" << endl << "Not enough points for OK action!" << endl;
                int retval;

                fMain->Disconnect("CloseWindow()");
                fMain->Connect("CloseWindow()", "TBananaEditor", this, "TryToClose()");
                new TGMsgBox(gClient->GetRoot(), fMain, fMain->GetWindowName(), "At least 3 points are required!",
                             kMBIconStop, kMBClose, &retval);
                fMain->Disconnect("CloseWindow()");
                fMain->Connect("CloseWindow()", "TBananaEditor", this, "DoExit()");
                // exit without doint the OK action
                return;
            }
        }
        // disconnect slots
        fCanvas->Disconnect("ProcessedEvent(Int_t,Int_t,Int_t,TObject*)", this,
                            "EditBanana(Int_t,Int_t,Int_t,TObject*)");
        fCanvas->Disconnect("ProcessedEvent(Int_t,Int_t,Int_t,TObject*)", this,
                            "Make2DBanana(Int_t,Int_t,Int_t,TObject*)");
        fCanvas->SetEditable(true);

        // if necessary, add last point at the same coordinates as the first one to enclose the region
        double x_first, y_first, x_last, y_last;
        TIter next(fBananaListTemp);
        while (TObject *obj = next())
        {
            fGraph = (TGraph *)obj;
            if (BananaChanged(*fGraph, *fBananaList))
            {
                fGraph->GetPoint(0, x_first, y_first);
                fGraph->GetPoint(fGraph->GetN() - 1, x_last, y_last);
                if ((x_first != x_last) || (y_first != y_last))
                {
                    fGraph->SetEditable(true);
                    fGraph->SetPoint(fGraph->GetN(), x_first, y_first);
                }
            }
            fGraph->SetEditable(false);
        }
    }
    // disconnect slots
    if ((fBananaEditStatus == kAddBanana1D) || (fBananaEditStatus == kEditBanana1D))
    {
        fCanvas->Disconnect("Highlighted(TVirtualPad*, TObject*, Int_t, Int_t)", this,
                            "ListedForHighlightPoint(TVirtualPad*, TObject*, Int_t, Int_t)");
        fCanvas->Disconnect("ProcessedEvent(Int_t,Int_t,Int_t,TObject*)", this,
                            "EditBanana(Int_t,Int_t,Int_t,TObject*)");
    }

    fGraph = 0;
    fBananaEditStatus = kNothing;
    fMain->HideFrame(hframe0);

    // replace fBananaList with the temporary one
    // fBananaList->Delete(); // delete all list members
    // delete fBananaList;
    // fBananaList = (TList *)fBananaListTemp->Clone("fBananaList");

    // check for new bananas

    // check for deleted
    // if (fBananaListTemp->GetSize() != fBananaList->GetSize())
    // {
    //   TIter next(fBananaList);
    //   while (TObject *obj = next())
    //   {
    //     if (fBananaListTemp->FindObject(obj) != 0)
    //       continue;
    //     delete obj;
    //     fBananaList->Remove(obj);
    //   }
    // }

    fBtnNewBanana->SetState(kButtonUp);
    fBtnEditBanana->SetState(kButtonUp);
    // if (IsEdited())
    //     fBtnSave->SetState(kButtonUp);
    fBtnExit->SetState(kButtonUp);

    // Keep confirmed and temporary objects independent. Sharing these pointers
    // made a later Cancel delete objects still referenced by fBananaList.
    if (fOwnsBananaList)
        fBananaList->Delete();
    else
        fBananaList->Clear("nodelete");

    TIter next_temp(fBananaListTemp);
    while (TObject *obj_temp = next_temp())
    {
        fBananaList->Add(obj_temp->Clone());
    }
    DeleteDiscardedBananas();

    DrawAllBananas(); // refresh all bananas
}

void TBananaEditor::ListedForHighlightPoint(TVirtualPad * /*pad*/, TObject *selected, Int_t x, Int_t /*y*/)
{
    // (void *)pad;
    if (x != 1 && x != 4 && x != 7)
        selectedPoint = -1;
    else
        selectedPoint = x;
    fGraph = (TGraph *)selected;
}

void TBananaEditor::DoEditBanana()
{
    fMain->ShowFrame(hframe0);
    fBtnNewBanana->SetState(kButtonDisabled);
    fBtnEditBanana->SetState(kButtonDisabled);
    // fBtnSave->SetState(kButtonDisabled);
    fBtnExit->SetState(kButtonDisabled);

    if (fHist->InheritsFrom(TH2::Class()))
    {
        fBananaEditStatus = kEditBanana2D;
    }
    else if (fHist->InheritsFrom(TH1::Class()))
    {
        cout << "inherits from th1 " << endl;
        fBananaEditStatus = kEditBanana1D;
        fCanvas->Connect("Highlighted(TVirtualPad*, TObject*, Int_t, Int_t)", "TBananaEditor", this,
                         "ListedForHighlightPoint(TVirtualPad*, TObject*, Int_t, Int_t)");
    }
    fCanvas->Connect("ProcessedEvent(Int_t,Int_t,Int_t,TObject*)", "TBananaEditor", this,
                     "EditBanana(Int_t,Int_t,Int_t,TObject*)");

    DrawAllBananas();
}

void TBananaEditor::MoveGraphPoints(TGraph *g, Double_t dx, Double_t dy)
{
    Double_t x = 0, y = 0;
    for (Int_t i = 0; i < g->GetN(); i++)
    {
        g->GetPoint(i, x, y);
        x += dx;
        y += dy;
        g->SetPoint(i, x, y);
    }
}

void TBananaEditor::EditBanana(Int_t event, Int_t px, Int_t /*py*/, TObject *selected)
{
    // if(event == 61) fGraph->SetEditable(false);

    if (fBananaEditStatus == kNothing)
    {
        fCanvas->Disconnect("ProcessedEvent(Int_t,Int_t,Int_t,TObject*)", this,
                            "EditBanana(Int_t,Int_t,Int_t,TObject*)");
        return;
    }

    if (fBananaEditStatus == kEditBanana2D)
    {
        // nothing to do, all is already handled by the default ROOT code
    }
    if (fBananaEditStatus == kEditBanana1D)
    {
        if (fHist->InheritsFrom(TH1::Class()))
        {
            // move points in case axis range change
            if (selected->InheritsFrom(TAxis::Class()))
            {
                DrawBanana(fGraph);
                fCanvas->SetCursor(kHand);
                return;
            }
            // moving the banana-gate
            if (event != 21)
                return;
            if (selected->InheritsFrom(TGraph::Class()))
            {
                if (selectedPoint == -1)
                    return;
                fGraph = (TGraph *)selected;
                fGraph->SetEditable(true);
                // get histogram coordinates
                double xmouse = gPad->PadtoX(gPad->AbsPixeltoX(px));
                // double ymouse = gPad->PadtoX(gPad->AbsPixeltoX(py)); // unused
                double xpoint, ypoint; // double xpoint = fGraph->GetPointX(selectedPoint);
                fGraph->GetPoint(selectedPoint, xpoint, ypoint);
                double dx = xmouse - xpoint;
                double x;
                double y;
                if (selectedPoint == 1)
                {
                    fGraph->GetPoint(0, x, y);
                    fGraph->SetPoint(0, x + dx, y);
                    fGraph->GetPoint(1, x, y);
                    fGraph->SetPoint(1, x + dx, y);
                    fGraph->GetPoint(2, x, y);
                    fGraph->SetPoint(2, x + dx, y);

                    fGraph->GetPoint(6, x, y);
                    fGraph->SetPoint(6, x + dx / 2., y);
                    fGraph->GetPoint(7, x, y);
                    fGraph->SetPoint(7, x + dx / 2., y);
                    fGraph->GetPoint(8, x, y);
                    fGraph->SetPoint(8, x + dx / 2., y);
                }
                if (selectedPoint == 7)
                {
                    MoveGraphPoints(fGraph, dx, 0);
                    // fGraph->MovePoints(dx,0); //since ROOT>6.2x
                }
                if (selectedPoint == 4)
                {
                    fGraph->GetPoint(3, x, y);
                    fGraph->SetPoint(3, x + dx, y);
                    fGraph->GetPoint(4, x, y);
                    fGraph->SetPoint(4, x + dx, y);
                    fGraph->GetPoint(5, x, y);
                    fGraph->SetPoint(5, x + dx, y);

                    fGraph->GetPoint(6, x, y);
                    fGraph->SetPoint(6, x + dx / 2., y);
                    fGraph->GetPoint(7, x, y);
                    fGraph->SetPoint(7, x + dx / 2., y);
                    fGraph->GetPoint(8, x, y);
                    fGraph->SetPoint(8, x + dx / 2., y);
                }
                fCanvas->cd();
                fGraph->Draw("PF");
                fCanvas->Modified();
                fCanvas->Update();
                fGraph->SetEditable(false);
            }
        }
    }
}

void TBananaEditor::Make2DBanana(Int_t event, Int_t px, Int_t py, TObject * /*selected*/)
{
    // if((selected->InheritsFrom(TH2::Class())) || (selected->InheritsFrom(TGraph::Class())))
    {
        fCanvas->SetCursor(kCross);
        // if(event == 61) return;
        if (event == 11) // 11= single left click
        {
            gPad->GetCanvas()->FeedbackMode(kTRUE);
            // fGraph->AddPoint(gPad->PadtoX(gPad->AbsPixeltoX(px)), gPad->PadtoY(gPad->AbsPixeltoY(py))); //>ROOT 6.2?
            fGraph->SetPoint(fGraph->GetN(), gPad->PadtoX(gPad->AbsPixeltoX(px)), gPad->PadtoY(gPad->AbsPixeltoY(py)));
            fCanvas->cd();
            fCanvas->SetEditable(true);
            fGraph->Draw("LP");
            fCanvas->Modified();
            fCanvas->Update();
            fCanvas->SetEditable(false);
            return;
        }
        if (event == 61) // double click
        {
            OkAction();
        }
    }
}

void TBananaEditor::DrawAllBananas()
{
    TIter next(fBananaListTemp);
    while (TObject *obj = next())
    {
        TGraph *gr = (TGraph *)obj;
        DrawBanana(gr);
    }
}

void TBananaEditor::DrawBanana(TGraph *gr)
{
    if (!gr)
        return;
    if (fHist->InheritsFrom(TH2::Class()))
    {
        gr->SetLineWidth(3);
        gr->SetMarkerStyle(20);
        gr->SetMarkerSize(1.);
        if (fBananaEditStatus == kEditBanana2D)
        {
            gr->SetHighlight(true);
            gr->SetEditable(true);
            gr->SetMarkerColor(kAzure); // blue for editing
        }
        else if (fBananaEditStatus == kAddBanana2D)
        {
            gr->SetHighlight(true);
            gr->SetEditable(true);
            gr->SetMarkerColor(kViolet + 1); // Forest green for adding
            gr->SetLineColor(kMagenta + 2);
        }
        else
        {
            gr->SetHighlight(false);
            gr->SetEditable(false);
            gr->SetMarkerColor(kRed + 1); // Red-orange for display
            gr->SetLineColor(kYellow + 2);
        }
        fCanvas->cd();
        gr->Draw("LP");
        fCanvas->Modified();
        fCanvas->Update();
    }
    else if (fHist->InheritsFrom(TH1::Class()))
    {
        double x_min, x_max;
        double y_min, y_max;
        gPad->GetRangeAxis(x_min, y_min, x_max, y_max);
        double y_mid = (y_max + y_min) / 2.;
        double x_point, y_point;
        double ydown = y_min - abs(y_max);
        double yup = y_max + abs(y_max);

        gr->GetPoint(0, x_point, y_point);
        gr->SetPoint(0, x_point, ydown); // 0
        gr->SetPoint(1, x_point, y_mid); // 0
        gr->SetPoint(2, x_point, yup);   // 0

        gr->GetPoint(3, x_point, y_point);
        gr->SetPoint(3, x_point, yup);   // 3
        gr->SetPoint(4, x_point, y_mid); // 4 ! important
        gr->SetPoint(5, x_point, ydown); // 5

        gr->GetPoint(6, x_point, y_point);
        gr->SetPoint(6, x_point, ydown); // 6
        gr->SetPoint(7, x_point, y_mid); // 7 ! important
        gr->SetPoint(8, x_point, ydown); // 8

        gr->SetFillStyle(3001);

        if (fBananaEditStatus == kEditBanana1D)
        {
            gr->SetHighlight(true);
            gr->SetEditable(false);
            gr->SetMarkerColor(kAzure); // Professional blue for editing
            // fGraph->SetFillColor(kAzure);
        }
        else
        {
            gr->SetHighlight(false);
            gr->SetEditable(false);
            gr->SetMarkerColor(kOrange + 8); // Red-orange for display
            gr->SetFillColor(kOrange + 8);
        }
        fCanvas->cd();
        gr->Draw("PF");
        fCanvas->Modified();
        fCanvas->Update();
    }
}

void TBananaEditor::AddNewBanana()
{
    fGraph = new TGraph();
    fGraph->SetLineWidth(3);
    fGraph->SetMarkerStyle(20);
    fGraph->SetMarkerSize(1.);
    // set name for tgraph-banana
    char name[256];
    snprintf(name, sizeof(name), "%s_%i", GetDefaultBananaNamePrefix().c_str(), GetNextFreeBananaNumber());
    fGraph->SetName(name);
    cout << "new banana name: " << fGraph->GetName() << endl;
    // add banana to the temporary banana list
    fBananaListTemp->Add(fGraph);

    if (fHist->InheritsFrom(TH2::Class()))
    {
        fMain->ShowFrame(hframe0);
        fBtnNewBanana->SetState(kButtonDisabled);
        fBtnEditBanana->SetState(kButtonDisabled);
        // fBtnSave->SetState(kButtonDisabled);
        fBtnExit->SetState(kButtonDisabled);

        fBananaEditStatus = kAddBanana2D;
        fGraph->SetMarkerColor(kViolet + 1); // Forest green for adding
        fGraph->SetLineColor(kMagenta + 2);
        // fGraph->SetMarkerColor(kGreen + 2); // Forest green for new banana
        fCanvas->SetEditable(false);
        fCanvas->Connect("ProcessedEvent(Int_t,Int_t,Int_t,TObject*)", "TBananaEditor", this,
                         "Make2DBanana(Int_t,Int_t,Int_t,TObject*)");
    }
    else if (fHist->InheritsFrom(TH1::Class()))
    {
        fBananaEditStatus = kAddBanana1D;

        double x_min, x_max;
        double y_min, y_max;
        gPad->GetRangeAxis(x_min, y_min, x_max, y_max);
        double x_mid = (x_max + x_min) / 2.;
        double y_mid = (y_max + y_min) / 2.;

        double xleft = x_mid - abs(0.1 * (x_max - x_min));
        double xright = x_mid + abs(0.1 * (x_max - x_min));
        double ydown = y_min - abs(y_min);
        double yup = y_max + abs(y_max);

        int n = fGraph->GetN();

        fGraph->SetPoint(n++, xleft, ydown);  // 0
        fGraph->SetPoint(n++, xleft, y_mid);  // 1 ! important
        fGraph->SetPoint(n++, xleft, yup);    // 2
        fGraph->SetPoint(n++, xright, yup);   // 3
        fGraph->SetPoint(n++, xright, y_mid); // 4 ! important
        fGraph->SetPoint(n++, xright, ydown); // 5
        fGraph->SetPoint(n++, x_mid, ydown);  // 6
        fGraph->SetPoint(n++, x_mid, y_mid);  // 7 ! important
        fGraph->SetPoint(n++, x_mid, ydown);  // 8
        fGraph->SetMarkerColor(kOrange + 8);  // Red-orange for display
        fGraph->SetHighlight(false);
        fGraph->SetEditable(false);
        fGraph->SetFillStyle(3001);
        fGraph->SetFillColor(kOrange + 8);

        fCanvas->cd();
        fGraph->Draw("PF");
        fCanvas->Modified();
        fCanvas->Update();

        selectedPoint = -1;
        DoEditBanana();
    }
}

// check if some modifications has been done since last SAVE was clicked
bool TBananaEditor::IsEdited()
{
    if (fBananaList->GetSize() != fBananaListTemp->GetSize())
        return true;
    TIter next(fBananaListTemp);
    while (auto *graph = static_cast<TGraph *>(next()))
    {
        if (BananaChanged(*graph, *fBananaList))
            return true;
    }
    return false;
}

bool TBananaEditor::SaveBananas(const TList &bananas)
{
    if (fSaveFileName.empty())
        return true;

    decltype(fSavedBananas) currentBananas;
    std::vector<const TGraph *> changed;
    TIter next(&bananas);
    while (auto *graph = static_cast<TGraph *>(next()))
    {
        const auto [entry, inserted] =
            currentBananas.emplace(graph->GetName(), BananaPoints(*graph));
        if (!inserted)
        {
            std::cerr << "Duplicate banana name: " << graph->GetName() << '\n';
            return false;
        }
        const auto saved = fSavedBananas.find(entry->first);
        if (saved == fSavedBananas.end() || saved->second != entry->second)
            changed.push_back(graph);
    }

    std::vector<std::string> removed;
    for (const auto &saved : fSavedBananas)
    {
        if (currentBananas.find(saved.first) == currentBananas.end())
            removed.push_back(saved.first);
    }
    if (changed.empty() && removed.empty())
        return true;

    TDirectory::TContext directoryContext;
    std::unique_ptr<TFile> outputFile(TFile::Open(fSaveFileName.c_str(), "UPDATE"));
    if (!outputFile || outputFile->IsZombie() || !outputFile->IsWritable() ||
        outputFile->TestBit(TFile::kRecovered))
    {
        std::cerr << "Cannot update banana file: " << fSaveFileName << '\n';
        return false;
    }

    for (const auto *graph : changed)
    {
        const char *name = graph->GetName();
        if (outputFile->GetKey(name) && fSavedBananas.find(name) == fSavedBananas.end())
        {
            std::cerr << "A ROOT object named " << name << " already exists in "
                      << fSaveFileName << '\n';
            return false;
        }
    }

    outputFile->cd();
    for (const auto *graph : changed)
    {
        if (WriteBananaObject(*graph) <= 0)
        {
            std::cerr << "Cannot save banana " << graph->GetName() << " to " << fSaveFileName << '\n';
            return false;
        }
        fSavedBananas[graph->GetName()] = currentBananas.at(graph->GetName());
    }
    for (const auto &name : removed)
    {
        outputFile->Delete((name + ";*").c_str());
        fSavedBananas.erase(name);
    }

    outputFile->Close();
    if (outputFile->TestBit(TFile::kWriteError))
    {
        std::cerr << "Error writing banana file: " << fSaveFileName << '\n';
        return false;
    }
    std::cout << "Bananas saved to: " << fSaveFileName << '\n';
    return true;
}

void TBananaEditor::DoSave()
{
    SaveBananas(*fBananaList);
}

// void TBananaEditor::NewBananasFromEditor(TList *bananaList)
// {

// }

void TBananaEditor::DoExit()
{
    if (fClosing)
    {
        return;
    }

    const TList *bananasToSave = fBananaList;

    if (IsEdited())
    {
        int retval = kMBCancel;
        fMain->Disconnect("CloseWindow()");
        fMain->Connect("CloseWindow()", "TBananaEditor", this, "TryToClose()");
        new TGMsgBox(gClient->GetRoot(), fMain, fMain->GetWindowName(),
                     "Some modifications were NOT SAVED. Save before exiting?", kMBIconExclamation,
                     kMBYes | kMBNo | kMBCancel, &retval);
        fMain->Disconnect("CloseWindow()");
        fMain->Connect("CloseWindow()", "TBananaEditor", this, "DoExit()");
        if (retval == kMBYes)
            bananasToSave = fBananaListTemp;
        else if (retval != kMBNo)
            return;
    }
    if (!SaveBananas(*bananasToSave))
    {
        SetStatusText("Could not save bananas. See terminal for details.", 0);
        return;
    }
    Emit("ClosingBananaEditor(Int_t)", fID);
    CloseWindow();
}

void TBananaEditor::TryToClose()
{
    cout
        << "***TBananaEditor::TryToClose()" << endl
        << "Cannot close the window now! Possible reasons:\n   1)A message window is opened \n   2)Window is in editor "
           "mode"
        << endl;
}

void TBananaEditor::CloseWindow()
{
    if (fClosing)
    {
        return;
    }
    fClosing = true;

    if (fHist && fHist->InheritsFrom(TH2::Class()))
    {
        TAxis *xaxis = fHist->GetXaxis();
        TAxis *yaxis = fHist->GetYaxis();

        const int firstX = xaxis->GetFirst();
        const int lastX = xaxis->GetLast();
        const int firstY = yaxis->GetFirst();
        const int lastY = yaxis->GetLast();

        gLastHistogramViewRange.xmin = xaxis->GetBinLowEdge(firstX);
        gLastHistogramViewRange.xmax = xaxis->GetBinUpEdge(lastX);
        gLastHistogramViewRange.ymin = yaxis->GetBinLowEdge(firstY);
        gLastHistogramViewRange.ymax = yaxis->GetBinUpEdge(lastY);
        gLastHistogramViewRange.valid =
            gLastHistogramViewRange.xmin < gLastHistogramViewRange.xmax &&
            gLastHistogramViewRange.ymin < gLastHistogramViewRange.ymax;
    }

    if (fBananaListTemp)
    {
        delete fBananaListTemp;
        fBananaListTemp = nullptr;
    }
    DeleteDiscardedBananas();

    // ROOT deletes a TGMainFrame asynchronously. Disconnect callbacks first so
    // queued GUI events cannot re-enter this stack-allocated editor while the
    // deep-cleanup frame and embedded canvas are being destroyed.
    if (fCanvas)
    {
        fCanvas->Disconnect(nullptr, this, nullptr);
    }
    if (fMain)
    {
        fMain->Disconnect(nullptr, this, nullptr);
    }

    Emit("ClosingBananaWindow(TBananaEditor*)", this);

    TGMainFrame *main_frame = fMain;
    fMain                  = nullptr;
    fCanvas                = nullptr;
    fEcan                  = nullptr;
    if (main_frame)
    {
        main_frame->CloseWindow();
    }
}

void TBananaEditor::SetStatusText(const char *txt, Int_t pi)
{
    // Set text in status bar.
    if (!fStatusBar)
        return;
    fStatusBar->SetText(txt, pi);
}

void TBananaEditor::EventInfo(Int_t event, Int_t px, Int_t py, TObject *selected)
{
    //  Writes the event status in the status bar parts
    const char *text0, *text1, *text3;
    char text2[50];
    if (!fStatusBar)
        return;

    text0 = selected ? selected->GetTitle() : "";
    SetStatusText(text0, 0);
    text1 = selected ? selected->GetName() : "";
    SetStatusText(text1, 1);
    if (event == kKeyPress)
        sprintf(text2, "%c", (char)px);
    else
        sprintf(text2, "%d,%d", px, py);
    SetStatusText(text2, 2);
    text3 = selected ? selected->GetObjectInfo(px, py) : "";
    SetStatusText(text3, 3);
}

void TBananaEditor::AdjustContextMenu()
{
    /*
    //TH2F
       cl = gROOT->GetClass("TH2F");
       cl->MakeCustomMenuList();
       ml = cl->GetMenuList();
       for(int i=0;i<16;i++) {mi = (TClassMenuItem*)ml->At(1); delete mi;}
       mi = (TClassMenuItem*)ml->At(4); delete mi;
       for(int i=0;i<17;i++) {mi = (TClassMenuItem*)ml->At(6); delete mi;}
       mi = new TClassMenuItem(TClassMenuItem::kPopupSeparator,cl);
       ml->AddLast(mi);
       mi = new TClassMenuItem(TClassMenuItem::kPopupUserFunction,TBananaEditor::Class(), "Unzoom
    both","ContextUnZoomBoth",this,"TObject*",2); ml->AddLast(mi);
    //TH2D
       cl = gROOT->GetClass("TH2D");
       cl->MakeCustomMenuList();
       ml = cl->GetMenuList();
       for(int i=0;i<16;i++) {mi = (TClassMenuItem*)ml->At(1); delete mi;}
       mi = (TClassMenuItem*)ml->At(4); delete mi;
       for(int i=0;i<17;i++) {mi = (TClassMenuItem*)ml->At(6); delete mi;}
       mi = new TClassMenuItem(TClassMenuItem::kPopupSeparator,cl);
       ml->AddLast(mi);
       mi = new TClassMenuItem(TClassMenuItem::kPopupUserFunction,TBananaEditor::Class(), "Unzoom
    both","ContextUnZoomBoth",this,"TObject*",2);
    //TAxis
       cl = gROOT->GetClass("TAxis");
       cl->MakeCustomMenuList();
       ml = cl->GetMenuList();
       for(int i=0;i<7;i++) {mi = (TClassMenuItem*)ml->At(1); delete mi;}
       for(int i=0;i<3;i++) {mi = (TClassMenuItem*)ml->At(3); delete mi;}
       for(int i=0;i<21;i++) {mi = (TClassMenuItem*)ml->At(5); delete mi;}
    //TPaletteAxis
       cl = gROOT->GetClass("TPaletteAxis");
       cl->MakeCustomMenuList();
       ml = cl->GetMenuList();
       for(int i=0;i<8;i++) {mi = (TClassMenuItem*)ml->At(1); delete mi;}
       for(int i=0;i<17;i++) {mi = (TClassMenuItem*)ml->At(2); delete mi;}
    //Tcanvas
       cl = gROOT->GetClass("TCanvas");
       cl->MakeCustomMenuList();
       ml = cl->GetMenuList();
       for(int i=0;i<1;i++) {mi = (TClassMenuItem*)ml->At(1); delete mi;}
       for(int i=0;i<2;i++) {mi = (TClassMenuItem*)ml->At(2); delete mi;}
       for(int i=0;i<5;i++) {mi = (TClassMenuItem*)ml->At(3); delete mi;}
       for(int i=0;i<5;i++) {mi = (TClassMenuItem*)ml->At(4); delete mi;}
       for(int i=0;i<11;i++) {mi = (TClassMenuItem*)ml->At(9); delete mi;}
    //TPaveText
       cl = gROOT->GetClass("TPaveText");
       cl->MakeCustomMenuList();
       ml = cl->GetMenuList();
       ml->Delete();
    //TPaveStats
       cl = gROOT->GetClass("TPaveStats");
       cl->MakeCustomMenuList();
       ml = cl->GetMenuList();
       ml->Delete();
    //TFrame
       cl = gROOT->GetClass("TFrame");
       cl->MakeCustomMenuList();
       ml = cl->GetMenuList();
       ml->Delete();
       */
    const auto configureBananaMenu = [this](const char *className) {
        TClass *bananaClass = gROOT->GetClass(className);
        if (!bananaClass)
            return;

        bananaClass->SetContextMenuTitle("Banana");
        bananaClass->MakeCustomMenuList();
        TList *menu = bananaClass->GetMenuList();
        menu->Delete();

        menu->AddLast(new TClassMenuItem(TClassMenuItem::kPopupUserFunction,
                                         TBananaEditor::Class(), "Insert point",
                                         "ContextInsertPoint", this, "TObject*", 2));
        menu->AddLast(new TClassMenuItem(TClassMenuItem::kPopupUserFunction,
                                         TBananaEditor::Class(), "Remove point",
                                         "ContextRemovePoint", this, "TObject*", 2));
        menu->AddLast(new TClassMenuItem(TClassMenuItem::kPopupSeparator, bananaClass));
        menu->AddLast(new TClassMenuItem(TClassMenuItem::kPopupUserFunction,
                                         TBananaEditor::Class(), "Rename banana",
                                         "ContextRenameBanana", this, "TObject*", 2));
        menu->AddLast(new TClassMenuItem(TClassMenuItem::kPopupUserFunction,
                                         TBananaEditor::Class(), "Clone banana",
                                         "ContextCloneBanana", this, "TObject*", 2));
        menu->AddLast(new TClassMenuItem(TClassMenuItem::kPopupSeparator, bananaClass));
        menu->AddLast(new TClassMenuItem(TClassMenuItem::kPopupUserFunction,
                                         TBananaEditor::Class(), "Delete banana",
                                         "ContextDeleteBanana", this, "TObject*", 2));
    };

    // Newly drawn bananas are TGraph objects, while bananas loaded from a ROOT
    // file are TCutG objects. ROOT uses the concrete class for context menus.
    configureBananaMenu("TGraph");
    configureBananaMenu("TCutG");
}

void TBananaEditor::ContextInsertPoint(TObject *obj)
{
    if (obj->InheritsFrom(TGraph::Class()))
    {
        if (fBananaEditStatus == kEditBanana2D)
        {
            TGraph *gr = (TGraph *)obj;
            gr->InsertPoint();
        }
    }
}

void TBananaEditor::ContextRemovePoint(TObject *obj)
{
    if (obj->InheritsFrom(TGraph::Class()))
    {
        if (fBananaEditStatus == kEditBanana2D)
        {
            TGraph *gr = (TGraph *)obj;
            gr->RemovePoint();
        }
    }
}

void TBananaEditor::ContextDeleteBanana(TObject *obj)
{
    if (obj->InheritsFrom(TGraph::Class()))
    {
        if ((fBananaEditStatus == kEditBanana2D) || (fBananaEditStatus == kEditBanana1D))
        {
            TGraph *gr = (TGraph *)obj;
            // remove from canvas primitives and temporary banana list
            fBananaListTemp->Remove(gr);
            TList *l = fCanvas->GetListOfPrimitives();
            while (l && l->Remove(gr))
            {
            }
            if (fGraph == gr)
                fGraph = nullptr;

            // ROOT's context-menu dispatcher can still inspect the selected
            // object after this callback returns. Defer destruction until Done
            // or Cancel to avoid a use-after-free inside GUI event handling.
            fDiscardedBananas.emplace_back(gr);
            fCanvas->Modified();
            fCanvas->Update();
        }
    }
}

void TBananaEditor::DeleteDiscardedBananas()
{
    for (TObject *object : fDiscardedBananas)
        delete object;
    fDiscardedBananas.clear();
}

void TBananaEditor::ContextUnZoomBoth(TObject *obj)
{
    if (obj->InheritsFrom(TH2::Class()))
    {
        TH2 *mat = (TH2 *)obj;
        mat->GetXaxis()->UnZoom();
        mat->GetYaxis()->UnZoom();
    }
}

void TBananaEditor::ContextRenameBanana(TObject *obj)
{
    if (obj->InheritsFrom(TGraph::Class()))
    {
        auto *gr = static_cast<TGraph *>(obj);

        fMain->Disconnect("CloseWindow()");
        fMain->Connect("CloseWindow()", "TBananaEditor", this, "TryToClose()");

        char newName[256]{};
        new TGInputDialog(0, fMain, "Type new name for this banana", gr->GetName(), newName, kVerticalFrame);

        // ROOT returns two NUL bytes on Cancel and sets the second byte to 1
        // when the user confirms an empty name.
        const char *error = nullptr;
        if (newName[0] == '\0')
        {
            if (newName[1] == 1)
                error = "Invalid name!";
        }
        else if (std::strcmp(newName, gr->GetName()) != 0)
        {
            if (fBananaList->FindObject(newName) || fBananaListTemp->FindObject(newName))
                error = "TGraph with this name already exists";
            else
                gr->SetName(newName);
        }

        if (error)
        {
            int retval;
            new TGMsgBox(gClient->GetRoot(), fMain, fMain->GetWindowName(), error, kMBIconStop, kMBClose,
                         &retval);
        }

        fMain->Disconnect("CloseWindow()");
        fMain->Connect("CloseWindow()", "TBananaEditor", this, "DoExit()");
    }
}

void TBananaEditor::ContextCloneBanana(TObject *obj)
{
    if (obj->InheritsFrom(TGraph::Class()))
    {
        TGraph *gr = (TGraph *)obj;
        char name[256];
        snprintf(name, sizeof(name), "%s_%i", GetDefaultBananaNamePrefix().c_str(), GetNextFreeBananaNumber());
        fGraph = (TGraph *)gr->Clone(name);
        fBananaListTemp->Add(fGraph);
        if (fBananaEditStatus == kEditBanana2D)
        {
            // now calculate in which direction to move the banana
            double xmin = fHist->GetXaxis()->GetXmin();
            double xmax = fHist->GetXaxis()->GetXmax();
            double ymin = fHist->GetYaxis()->GetXmin();
            double ymax = fHist->GetYaxis()->GetXmax();
            // double* x = gr->GetX();
            // double avg=0;
            // for(int i=0;i<gr->GetN();i++) avg+=x[i];
            // avg = avg/(double)gr->GetN();
            MoveGraphPoints(fGraph, (xmax - xmin) * 0.1, (ymax - ymin) * 0.1);
            // fGraph->MovePoints((xmax-xmin)*0.1,(ymax-ymin)*0.1);
            fCanvas->cd();
            fGraph->Draw("LP");
        }
        else if (fBananaEditStatus == kEditBanana1D)
        {
            double xmin = fHist->GetXaxis()->GetXmin();
            double xmax = fHist->GetXaxis()->GetXmax();
            MoveGraphPoints(fGraph, (xmax - xmin) * 0.1, 0);
            // fGraph->MovePoints((xmax-xmin)*0.1,0);
            fCanvas->cd();
            fGraph->Draw("PF");
        }
        fCanvas->Update();
        fCanvas->Modified();
    }
}

int TBananaEditor::GetNextFreeBananaNumber()
{
    if (fBananaList->GetSize() == 0 && fBananaListTemp->GetSize() == 0)
        return 0;

    vector<int> banNumbers;
    TIter next_list(fBananaList);
    while (TObject *obj = next_list())
    {
        string str = obj->GetName();
        // get the number substring
        string r = str.substr(str.find_last_of("_") + 1);
        try
        {
            banNumbers.push_back(stoi(r));
        }
        catch (const std::exception &)
        {
        }
    }
    TIter next_temp(fBananaListTemp);
    while (TObject *obj = next_temp())
    {
        string str = obj->GetName();
        // get the number substring
        string r = str.substr(str.find_last_of("_") + 1);
        try
        {
            banNumbers.push_back(stoi(r));
        }
        catch (const std::exception &)
        {
        }
    }

    if (banNumbers.empty())
        return 0;

    int max = *max_element(banNumbers.begin(), banNumbers.end());
    return max + 1;
}

std::string TBananaEditor::GetDefaultBananaNamePrefix() const
{
    std::string prefix;
    if (fDefaultBananaNameEntry)
    {
        prefix = fDefaultBananaNameEntry->GetText();
    }

    if (prefix.empty())
    {
        prefix = fDefaultBananaNamePrefix;
    }

    if (prefix.empty())
    {
        prefix = fHist ? std::string(fHist->GetName()) + "_ban" : "banana";
    }

    return prefix;
}

void TBananaEditor::Init(const TGWindow *p, UInt_t w, UInt_t h, TH1 *histo, TList *graphBananaList, Int_t id)
{
    //   cout << "graphBananaList: " << graphBananaList->GetSize() << endl;
    if (!histo || !graphBananaList)
    {
        cout << "***TBananaEditor::Init()" << endl << "Fed by empty histogram or bananaList!!" << endl;
        return;
    }

    fID = id;
    AdjustContextMenu();
    fBananaEditStatus = kNothing;
    fHist = histo;
    if (fSaveFileName.empty()) // SaveToFile was not called, use passed-in list
    {
        fBananaList = graphBananaList;
        fOwnsBananaList = false;
        fBananaListTemp = (TList *)graphBananaList->Clone("fBananaListTemp");
    }

    fGraph = 0;

    /*testing*/
    if (!histo)
    {
        TH1D *h1 = new TH1D("h1", "h1", 1000, -2, 2);
        h1->FillRandom("gaus", 100000);
        // fHist = (TH1*)h1;

        TH2F *h2 = new TH2F("h2", "h2", 1000, 0., 20., 1000, 0., 20.);
        TF2 *xyg = new TF2("xyg", "xygaus", 0, 10, 0, 10);
        xyg->SetParameters(1, 5, 2, 5, 2); // amplitude, meanx,sigmax,meany,sigmay
        h2->FillRandom("xyg", 100000);
        fHist = (TH1 *)h2;
    }

    //   fMain = new TGMainFrame(0, w, h);
    fMain = new TGMainFrame((p != nullptr ? p : gClient->GetRoot()), w, h);
    fMain->SetCleanup(kDeepCleanup);
    fMain->Connect("CloseWindow()", "TBananaEditor", this, "DoExit()");
    fMain->DontCallClose(); // to avoid double deletions.
    // Create the embedded canvas
    fEcan = new TRootEmbeddedCanvas(0, fMain, w - 50, h - 50);
    Int_t wid = fEcan->GetCanvasWindowId();
    fCanvas = new TCanvas("Banana crafting canvas", 10, 10, wid);
    fEcan->AdoptCanvas(fCanvas);
    fCanvas->Connect("ProcessedEvent(Int_t,Int_t,Int_t,TObject*)", "TBananaEditor", this,
                     "EventInfo(Int_t,Int_t,Int_t,TObject*)");
    // key interactivity
    fCanvas->Connect("ProcessedEvent(Int_t,Int_t,Int_t,TObject*)", "TBananaEditor", this,
                     "KeyInteract(Int_t,Int_t,Int_t,TObject*)");

    // status bar
    Int_t parts[] = {45, 15, 10, 30};
    fStatusBar = new TGStatusBar(fMain, 50, 10, kVerticalFrame);
    fStatusBar->SetParts(parts, 4);
    fStatusBar->Draw3DCorner(kFALSE);

    // Create a horizontal frames
    // hiden frame with save and cancel buttons

    Pixel_t doneColor, cancelColor, exitColor, whiteColor;
    gClient->GetColorByName("#558B2F", doneColor);   // Olive green (matches avocado theme)
    gClient->GetColorByName("#8D6E63", cancelColor); // Warm brown (earth tone)
    gClient->GetColorByName("#B71C1C", exitColor);
    gClient->GetColorByName("#FFFFFF", whiteColor);

    hframe0 = new TGHorizontalFrame(fMain, 200, 40);

    fBtnOK = new TGTextButton(hframe0, "Do&ne");
    fBtnOK->ChangeBackground(doneColor);
    fBtnOK->Connect("Clicked()", "TBananaEditor", this, "OkAction()");
    hframe0->AddFrame(fBtnOK, new TGLayoutHints(kLHintsLeft, 4, 4, 4, 4));

    fBtnCancel = new TGTextButton(hframe0, "&Cancel ");
    fBtnCancel->ChangeBackground(cancelColor);
    fBtnCancel->Connect("Clicked()", "TBananaEditor", this, "CancelAction()");
    hframe0->AddFrame(fBtnCancel, new TGLayoutHints(kLHintsRight, 4, 4, 4, 4));

    // add banana frame
    hframe1 = new TGHorizontalFrame(fMain, 200, 40);

    TGHorizontalFrame *bananaControlFrame = new TGHorizontalFrame(hframe1, 200, 40);

    fBtnNewBanana = new TGTextButton(bananaControlFrame, "&Add new banana");
    fBtnNewBanana->Connect("Clicked()", "TBananaEditor", this, "AddNewBanana()");
    bananaControlFrame->AddFrame(fBtnNewBanana, new TGLayoutHints(kLHintsCenterX, 5, 5, 3, 4));

    fBtnEditBanana = new TGTextButton(bananaControlFrame, "&Edit banana");
    fBtnEditBanana->Connect("Clicked()", "TBananaEditor", this, "DoEditBanana()");
    bananaControlFrame->AddFrame(fBtnEditBanana, new TGLayoutHints(kLHintsCenterX, 5, 5, 3, 4));

    bananaControlFrame->AddFrame(new TGLabel(bananaControlFrame, "Default banana name"),
                                 new TGLayoutHints(kLHintsCenterY, 14, 4, 3, 4));
    if (fDefaultBananaNamePrefix.empty())
    {
        fDefaultBananaNamePrefix = Form("%s_ban", fHist->GetName());
    }
    fDefaultBananaNameEntry = new TGTextEntry(bananaControlFrame, fDefaultBananaNamePrefix.c_str());
    fDefaultBananaNameEntry->SetWidth(180);
    bananaControlFrame->AddFrame(fDefaultBananaNameEntry, new TGLayoutHints(kLHintsCenterY, 4, 5, 3, 4));

    hframe1->AddFrame(bananaControlFrame, new TGLayoutHints(kLHintsLeft | kLHintsCenterY, 0, 0, 0, 0));

    // fBtnSave = new TGTextButton(hframe1, "&Save & Send");
    // fBtnSave->Connect("Clicked()", "TBananaEditor", this, "DoSave()");
    // hframe1->AddFrame(fBtnSave, new TGLayoutHints(kLHintsLeft, 5, 5, 3, 4));
    // fBtnSave->SetState(kButtonDisabled);

    hframe1->AddFrame(new TGHorizontalFrame(hframe1), new TGLayoutHints(kLHintsExpandX));

    fBtnExit = new TGTextButton(hframe1, "&Exit editor");
    fBtnExit->ChangeBackground(exitColor);
    fBtnExit->SetTextColor(whiteColor);
    fBtnExit->Connect("Clicked()", "TBananaEditor", this, "DoExit()");
    hframe1->AddFrame(fBtnExit, new TGLayoutHints(kLHintsRight | kLHintsCenterY, 5, 5, 3, 4));

    //
    fMain->AddFrame(hframe0, new TGLayoutHints(kLHintsCenterX, 2, 2, 2, 2));
    fMain->AddFrame(fEcan, new TGLayoutHints(kLHintsTop | kLHintsLeft | kLHintsExpandX | kLHintsExpandY));
    fMain->AddFrame(fStatusBar, new TGLayoutHints(kLHintsExpandX, 5, 5, 10, 0));
    fMain->AddFrame(hframe1, new TGLayoutHints(kLHintsExpandX, 2, 2, 2, 2));
    // Set a name to the main frame
    fMain->SetWindowName("Banana editor");
    fMain->MapSubwindows();

    // Initialize the layout algorithm via Resize()
    fMain->Resize(fMain->GetDefaultSize());

    // Map main frame
    fMain->MapWindow();
    fMain->HideFrame(hframe0);

    DrawDefaultCanvas();

    gClient->WaitFor(fMain);
}

TBananaEditor::~TBananaEditor()
{
    if (fOwnsBananaList)
    {
        fBananaList->Delete();
        delete fBananaList;
    }
}

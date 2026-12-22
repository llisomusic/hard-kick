#pragma once
#include "UiCommon.h"
#include "../PluginProcessor.h"

// Navegador de presets: carpetas propias + ficha de informacion (descripcion, nota ideal, BPM). Todo ordenado alfabeticamente.
using namespace hkui;
class PresetBrowser : public juce::Component
{
public:
    std::function<void()> onPresetLoaded;

    explicit PresetBrowser(HardKickProcessor& p) : proc(p)
    {
        for (auto* l : { &folderList, &presetList }) { l->setRowHeight(24); l->setColour(juce::ListBox::backgroundColourId, col::panel); addAndMakeVisible(*l); }
        for (auto* l : { &hFolders, &hPresets, &hInfo, &hName, &hDesc, &hNote, &hBpm })
        { l->setColour(juce::Label::textColourId, col::dim); l->setFont(juce::Font(juce::FontOptions(12.f, juce::Font::bold))); addAndMakeVisible(*l); }
        hFolders.setText("FOLDERS", juce::dontSendNotification); hPresets.setText("PRESETS", juce::dontSendNotification);
        hInfo.setText("PRESET INFO", juce::dontSendNotification); hName.setText("Name", juce::dontSendNotification);
        hDesc.setText("Description (what is it for?)", juce::dontSendNotification);
        hNote.setText("Best note (e.g. F#1)", juce::dontSendNotification); hBpm.setText("BPM (e.g. 150-155)", juce::dontSendNotification);
        nameEd.setTextToShowWhenEmpty("Preset name", col::dim);
        descEd.setMultiLine(true, true); descEd.setReturnKeyStartsNewLine(true);
        for (auto* e : { &nameEd, &noteEd, &bpmEd }) addAndMakeVisible(*e);
        addAndMakeVisible(descEd);
        for (auto* b : { &newFolderBtn, &delFolderBtn, &saveBtn, &moveBtn, &delBtn, &loadBtn, &wizBtn }) addAndMakeVisible(*b);
        wizBtn.onClick = [this] { runKickWizard(proc, [this] { if (onPresetLoaded) onPresetLoaded(); say("Wizard kick created."); }); };
        newFolderBtn.onClick = [this] { newFolder(); };
        delFolderBtn.onClick = [this] { deleteFolder(); };
        saveBtn.onClick = [this] { saveCurrent(); };
        loadBtn.onClick = [this] { loadSelected(); };
        moveBtn.onClick = [this] { moveSelected(); };
        delBtn.onClick = [this] { deleteSelected(); };
        status.setColour(juce::Label::textColourId, col::accent2); addAndMakeVisible(status);
        addAndMakeVisible(searchEd); searchEd.setTextToShowWhenEmpty("Search name, style, tag...", col::dim);
        searchEd.onTextChange = [this] { refreshPresets(); };
        addAndMakeVisible(favBtn); favBtn.onClick = [this] { toggleFav(); };
        favBtn.setTooltip("Mark / unmark the selected preset as a favorite (they all appear in the Favorites folder)");
        { static const char* tg[] = { "raw", "euphoric", "screech", "sub", "hybrid", "clean" };
          for (int i = 0; i < 6; ++i) { auto& t = tagBtn[i]; t.setButtonText(juce::String(tg[i]).toUpperCase()); t.setClickingTogglesState(true); t.setColour(juce::TextButton::buttonOnColourId, col::accent);
            addAndMakeVisible(t); t.onClick = [this, i, tg] { for (int k = 0; k < 6; ++k) if (k != i) tagBtn[k].setToggleState(false, juce::dontSendNotification); searchEd.setText(tagBtn[i].getToggleState() ? juce::String(tg[i]) : juce::String(), true); }; } }
        loadFavs();
        refreshFolders();
        nameEd.setText(proc.presetName, false); descEd.setText(proc.presetInfo.desc, false);
        noteEd.setText(proc.presetInfo.note, false); bpmEd.setText(proc.presetInfo.bpm, false);
        // seleccionar la carpeta del preset actual
        const juce::String cur = proc.presetInfo.folder.isEmpty() ? juce::String("Unsorted") : proc.presetInfo.folder;
        const int idx = folders.indexOf(cur); folderList.selectRow(idx >= 0 ? idx : 0);
        setSize(820, 520);
    }

    void paint(juce::Graphics& g) override { g.fillAll(col::bg); }

    void resized() override
    {
        auto r = getLocalBounds().reduced(10);
        auto left = r.removeFromLeft(180); r.removeFromLeft(8);
        auto mid = r.removeFromLeft(240); r.removeFromLeft(8);
        hFolders.setBounds(left.removeFromTop(18));
        wizBtn.setBounds(left.removeFromBottom(28).reduced(2)); auto lb = left.removeFromBottom(28); delFolderBtn.setBounds(lb.removeFromRight(80).reduced(2)); newFolderBtn.setBounds(lb.reduced(2));
        folderList.setBounds(left);
        hPresets.setBounds(mid.removeFromTop(18));
        searchEd.setBounds(mid.removeFromTop(24).reduced(1, 0)); mid.removeFromTop(2);
        for (int row = 0; row < 2; ++row) { auto tr = mid.removeFromTop(22); const int tw = tr.getWidth() / 3; for (int i = 0; i < 3; ++i) tagBtn[row * 3 + i].setBounds(tr.removeFromLeft(tw).reduced(1, 1)); } mid.removeFromTop(3);
        auto mb = mid.removeFromBottom(28); favBtn.setBounds(mb.removeFromRight(86).reduced(2)); loadBtn.setBounds(mb.reduced(2));
        presetList.setBounds(mid);
        hInfo.setBounds(r.removeFromTop(18));
        status.setBounds(r.removeFromBottom(20));
        auto br = r.removeFromBottom(30);
        saveBtn.setBounds(br.removeFromLeft(r.getWidth() / 3).reduced(2)); moveBtn.setBounds(br.removeFromLeft(r.getWidth() / 3).reduced(2)); delBtn.setBounds(br.reduced(2));
        hName.setBounds(r.removeFromTop(16)); nameEd.setBounds(r.removeFromTop(26)); r.removeFromTop(4);
        auto row = r.removeFromTop(16); hNote.setBounds(row.removeFromLeft(r.getWidth() / 2)); hBpm.setBounds(row);
        auto row2 = r.removeFromTop(26); noteEd.setBounds(row2.removeFromLeft(r.getWidth() / 2).reduced(0, 0).withTrimmedRight(4)); bpmEd.setBounds(row2);
        r.removeFromTop(4); hDesc.setBounds(r.removeFromTop(16)); descEd.setBounds(r.reduced(0, 2));
    }

private:
    HardKickProcessor& proc;
    juce::ListBox folderList, presetList;
    juce::StringArray folders;                 // "Factory", "Unsorted", carpetas de usuario (ordenadas)
    struct Entry { juce::String name; juce::File file; int factoryIdx = -1; juce::String desc; juce::String key() const { return factoryIdx >= 0 ? "F:" + name : "U:" + file.getFullPathName(); } };
    std::vector<Entry> entries;
    juce::Label hFolders, hPresets, hInfo, hName, hDesc, hNote, hBpm, status;
    juce::TextEditor nameEd, noteEd, bpmEd, descEd, searchEd;
    juce::TextButton favBtn { "Favorite" }, tagBtn[6];
    juce::StringArray favs;
    juce::TextButton newFolderBtn { "New folder" }, delFolderBtn { "Delete" }, saveBtn { "Save current here" }, moveBtn { "Move to..." },
                     delBtn { "Delete preset" }, loadBtn { "LOAD" }, wizBtn { "Wizard..." };

    juce::String selFolder() const { const int i = folderList.getSelectedRow(); return i >= 0 && i < folders.size() ? folders[i] : juce::String(); }
    juce::File folderDir(const juce::String& f) const { return f == "Unsorted" ? HardKickProcessor::presetsRoot() : HardKickProcessor::presetsRoot().getChildFile(f); }
    static juce::String cleanName(juce::String s) { return juce::File::createLegalFileName(s.trim()); }

    void refreshFolders()
    {
        const auto keep = selFolder();
        juce::StringArray user;
        for (auto& d : HardKickProcessor::presetsRoot().findChildFiles(juce::File::findDirectories, false)) user.add(d.getFileName());
        user.sortNatural();
        folders.clear(); folders.add("Favorites"); folders.add("Factory"); folders.add("Unsorted"); folders.addArray(user);
        folderList.updateContent(); folderList.repaint();
        if (keep.isNotEmpty()) { const int i = folders.indexOf(keep); if (i >= 0) folderList.selectRow(i); }
        refreshPresets();
    }
    void loadFavs() { favs.clear(); auto f = favFile(); if (f.existsAsFile()) favs.addLines(f.loadFileAsString()); favs.removeEmptyStrings(); }
    void saveFavs() { auto f = favFile(); f.getParentDirectory().createDirectory(); f.replaceWithText(favs.joinIntoString("\n")); }
    static juce::File favFile() { return juce::File::getSpecialLocation(juce::File::userDocumentsDirectory).getChildFile("HardKick").getChildFile("favorites.txt"); }
    void toggleFav()
    {
        auto* e = selEntry(); if (e == nullptr) { say("Select a preset first."); return; }
        const auto k = e->key();
        if (favs.contains(k)) { favs.removeString(k); say("Removed from favorites."); } else { favs.add(k); say("Added to favorites."); }
        saveFavs(); const int keep = presetList.getSelectedRow(); refreshPresets(); presetList.selectRow(keep);
    }
    void collectAll(std::vector<Entry>& out)
    {
        auto names = HardKickProcessor::factoryPresetNames();
        for (int i : sortedOrder(names)) out.push_back({ names[i], {}, i, HardKickProcessor::factoryPresetDesc(i) });
        auto files = HardKickProcessor::presetsRoot().findChildFiles(juce::File::findFiles, true, "*.hkp");
        std::sort(files.begin(), files.end(), [](const juce::File& a, const juce::File& b) { return a.getFileNameWithoutExtension().compareNatural(b.getFileNameWithoutExtension()) < 0; });
        for (auto& x : files) out.push_back({ x.getFileNameWithoutExtension(), x, -1, HardKickProcessor::readPresetInfo(x).desc });
    }
    void refreshPresets()
    {
        entries.clear();
        const auto f = selFolder(); const auto q = searchEd.getText().trim().toLowerCase();
        if (q.isNotEmpty() || f == "Favorites")
        {
            std::vector<Entry> all; collectAll(all);   // la busqueda mira en TODAS las carpetas (nombre + descripcion)
            for (auto& e : all)
            {
                if (f == "Favorites" && !favs.contains(e.key())) continue;
                if (q.isNotEmpty() && !(e.name.toLowerCase().contains(q) || e.desc.toLowerCase().contains(q))) continue;
                entries.push_back(e);
            }
        }
        else if (f == "Factory")
        {
            auto names = HardKickProcessor::factoryPresetNames();
            for (int i : sortedOrder(names)) entries.push_back({ names[i], {}, i, {} });
        }
        else if (f.isNotEmpty())
        {
            auto files = folderDir(f).findChildFiles(juce::File::findFiles, false, "*.hkp");
            std::sort(files.begin(), files.end(), [](const juce::File& a, const juce::File& b) { return a.getFileNameWithoutExtension().compareNatural(b.getFileNameWithoutExtension()) < 0; });
            for (auto& x : files) entries.push_back({ x.getFileNameWithoutExtension(), x, -1, {} });
        }
        presetList.updateContent(); presetList.repaint();
        hPresets.setText(juce::String("PRESETS  (") + juce::String((int) entries.size()) + ")", juce::dontSendNotification);
    }
    const Entry* selEntry() const { const int i = presetList.getSelectedRow(); return i >= 0 && i < (int) entries.size() ? &entries[(size_t) i] : nullptr; }

    // dos modelos internos (carpetas / presets)
public:
    struct Model : juce::ListBoxModel
    {
        PresetBrowser& o; bool isFolder; Model(PresetBrowser& b, bool f) : o(b), isFolder(f) {}
        int getNumRows() override { return isFolder ? o.folders.size() : (int) o.entries.size(); }
        void paintListBoxItem(int row, juce::Graphics& g, int w, int h, bool sel) override
        {
            if (sel) g.fillAll(col::accent.withAlpha(0.5f));
            g.setColour(col::text); g.setFont(14.f);
            juce::String t;
            if (isFolder) { if (row < o.folders.size()) t = o.folders[row]; }
            else if (row < (int) o.entries.size()) t = (o.favs.contains(o.entries[(size_t) row].key()) ? juce::String::fromUTF8("\xE2\x98\x85 ") : juce::String("    ")) + o.entries[(size_t) row].name;
            g.drawText(t, 8, 0, w - 12, h, juce::Justification::centredLeft, true);
        }
        void selectedRowsChanged(int row) override { if (isFolder) o.refreshPresets(); else o.showInfo(row); }
        void listBoxItemDoubleClicked(int, const juce::MouseEvent&) override { if (!isFolder) o.loadSelected(); }
    };
private:
    Model folderModel { *this, true }, presetModel { *this, false };
    struct Init { Init(PresetBrowser& b) { b.folderList.setModel(&b.folderModel); b.presetList.setModel(&b.presetModel); } };
    Init initModels { *this };

    void showInfo(int row)
    {
        if (row < 0 || row >= (int) entries.size()) return;
        auto& e = entries[(size_t) row];
        nameEd.setText(e.name, false);
        if (e.factoryIdx >= 0) { descEd.setText(HardKickProcessor::factoryPresetDesc(e.factoryIdx), false); noteEd.setText(e.factoryIdx == 0 ? "" : "Any (set Root)", false); bpmEd.setText(e.factoryIdx == 0 ? "" : "150-160", false); }
        else { auto pi = HardKickProcessor::readPresetInfo(e.file); descEd.setText(pi.desc, false); noteEd.setText(pi.note, false); bpmEd.setText(pi.bpm, false); }
    }
    void say(const juce::String& s) { status.setText(s, juce::dontSendNotification); }

    void loadSelected()
    {
        auto* e = selEntry(); if (e == nullptr) { say("Select a preset first."); return; }
        if (e->factoryIdx >= 0) proc.applyFactoryPreset(e->factoryIdx); else proc.loadPreset(e->file);
        say("Loaded: " + e->name);
        if (onPresetLoaded) onPresetLoaded();
    }
    void saveCurrent()
    {
        auto f = selFolder();
        if (f == "Factory" || f == "Favorites") { f = "Unsorted"; }
        const auto nm = cleanName(nameEd.getText());
        if (nm.isEmpty()) { say("Type a name first."); return; }
        auto dir = folderDir(f); dir.createDirectory();
        proc.presetName = nm;
        proc.presetInfo = { descEd.getText(), noteEd.getText().trim(), bpmEd.getText().trim(), f == "Unsorted" ? juce::String() : f };
        proc.savePreset(dir.getChildFile(nm + ".hkp"));
        refreshFolders(); const int i = folders.indexOf(f); if (i >= 0) folderList.selectRow(i);
        for (size_t k = 0; k < entries.size(); ++k) if (entries[k].name == nm) presetList.selectRow((int) k);
        say("Saved in " + f);
        if (onPresetLoaded) onPresetLoaded();
    }
    void newFolder()
    {
        auto* w = new juce::AlertWindow("New folder", "Folder name (e.g. Kicks for anticlimax)", juce::MessageBoxIconType::NoIcon);
        w->addTextEditor("n", "", ""); w->addButton("Create", 1); w->addButton("Cancel", 0);
        juce::Component::SafePointer<PresetBrowser> sp(this);
        w->enterModalState(true, juce::ModalCallbackFunction::create([sp, w](int r)
        {
            if (r == 1 && sp != nullptr)
            {
                const auto n = cleanName(w->getTextEditorContents("n"));
                if (n.isNotEmpty() && n != "Factory" && n != "Unsorted" && n != "Favorites") { HardKickProcessor::presetsRoot().getChildFile(n).createDirectory(); sp->refreshFolders(); const int i = sp->folders.indexOf(n); if (i >= 0) sp->folderList.selectRow(i); sp->say("Folder created."); }
            }
            delete w;
        }), false);
    }
    void deleteFolder()
    {
        const auto f = selFolder();
        if (f == "Factory" || f == "Unsorted" || f == "Favorites" || f.isEmpty()) { say("This folder can't be deleted."); return; }
        auto d = folderDir(f);
        if (d.getNumberOfChildFiles(juce::File::findFilesAndDirectories) > 0) { say("Folder not empty: move or delete its presets first."); return; }
        d.deleteFile(); refreshFolders(); say("Folder deleted.");
    }
    void moveSelected()
    {
        auto* e = selEntry();
        if (e == nullptr || e->factoryIdx >= 0) { say("Select one of your presets (factory presets can't be moved)."); return; }
        juce::PopupMenu m; juce::StringArray targets;
        for (auto& f : folders) if (f != "Factory" && f != "Favorites" && f != selFolder()) { targets.add(f); m.addItem(targets.size(), f); }
        if (targets.isEmpty()) { say("Create another folder first."); return; }
        const auto src = e->file;
        juce::Component::SafePointer<PresetBrowser> sp(this);
        m.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&moveBtn), [sp, targets, src](int r)
        {
            if (sp == nullptr || r <= 0) return;
            const auto t = targets[r - 1]; auto dir = sp->folderDir(t); dir.createDirectory();
            auto dst = dir.getChildFile(src.getFileName());
            if (dst.existsAsFile()) { sp->say("A preset with that name already exists there."); return; }
            if (src.moveFileTo(dst)) { sp->refreshFolders(); sp->say("Moved to " + t); }
        });
    }
    void deleteSelected()
    {
        auto* e = selEntry();
        if (e == nullptr || e->factoryIdx >= 0) { say("Select one of your presets."); return; }
        e->file.moveToTrash(); refreshPresets(); say("Preset deleted.");
    }
};

#include <Geode/Geode.hpp>
#include <Geode/modify/MenuLayer.hpp>
#include <Geode/ui/Popup.hpp>
#include <Geode/ui/TextInput.hpp>
#include <Geode/utils/web.hpp>
#include <Geode/utils/file.hpp>
#include <algorithm>
#include <cctype>

using namespace geode::prelude;
using StringList = std::vector<std::string>;

struct GitHubRepoEntry {
    std::string name;
    std::string author;
    std::string fullName;
    std::string description;
    std::string defaultBranch;
    std::string actionUrl;
    std::string releaseUrl;
};

static std::string toLowerStr(std::string s) {
    std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return std::tolower(c); });
    return s;
}

class GitHubDirectoryPopup : public geode::Popup {
protected:
    TextInput* m_searchInput = nullptr;
    CCLayer* m_listContainer = nullptr;
    CCLabelBMFont* m_statusLabel = nullptr;
    async::TaskHolder<web::WebResponse> m_listener;
    async::TaskHolder<web::WebResponse> m_infoListener;
    async::TaskHolder<web::WebResponse> m_installMetaListener;
    async::TaskHolder<web::WebResponse> m_installFileListener;
    std::vector<GitHubRepoEntry> m_results;
    int m_page = 0;
    static constexpr int ITEMS_PER_PAGE = 4;

    bool init() {
        if (!Popup::init(445.f, 275.f)) return false;
        this->setTitle("Universal Geode Rejects");

        m_searchInput = TextInput::create(275.f, "Search GitHub mods...");
        m_searchInput->setPosition({165.f, m_size.height - 48.f});
        m_mainLayer->addChild(m_searchInput);

        auto searchMenu = CCMenu::create();
        searchMenu->setPosition({0.f, 0.f});
        m_mainLayer->addChild(searchMenu);

        auto searchSpr = ButtonSprite::create("Search", "goldFont.fnt", "GJ_button_01.png", 0.7f);
        searchSpr->setScale(0.65f);
        auto searchBtn = CCMenuItemSpriteExtra::create(searchSpr, this, menu_selector(GitHubDirectoryPopup::onSearchClicked));
        searchBtn->setPosition({365.f, m_size.height - 48.f});
        searchMenu->addChild(searchBtn);

        auto tipLabel = CCLabelBMFont::create("Note: Repos need 'geode' in their name, tags, or description to appear.", "chatFont.fnt");
        tipLabel->setScale(0.45f);
        tipLabel->setColor({180, 215, 255});
        tipLabel->setPosition({m_size.width / 2.f, m_size.height - 70.f});
        m_mainLayer->addChild(tipLabel);

        m_statusLabel = CCLabelBMFont::create("Loading mods from GitHub...", "chatFont.fnt");
        m_statusLabel->setScale(0.55f);
        m_statusLabel->setPosition({m_size.width / 2.f, 18.f});
        m_mainLayer->addChild(m_statusLabel);

        auto prevSpr = CCSprite::createWithSpriteFrameName("GJ_arrow_01_001.png");
        prevSpr->setScale(0.6f);
        auto prevBtn = CCMenuItemSpriteExtra::create(prevSpr, this, menu_selector(GitHubDirectoryPopup::onPrevPage));
        prevBtn->setPosition({25.f, 20.f});
        searchMenu->addChild(prevBtn);

        auto nextSpr = CCSprite::createWithSpriteFrameName("GJ_arrow_01_001.png");
        nextSpr->setFlipX(true);
        nextSpr->setScale(0.6f);
        auto nextBtn = CCMenuItemSpriteExtra::create(nextSpr, this, menu_selector(GitHubDirectoryPopup::onNextPage));
        nextBtn->setPosition({m_size.width - 25.f, 20.f});
        searchMenu->addChild(nextBtn);

        m_listContainer = CCLayer::create();
        m_mainLayer->addChild(m_listContainer);

        this->searchGitHub("");
        return true;
    }

    std::string urlEncode(std::string const& str) {
        std::string encoded;
        for (unsigned char c : str) {
            if (std::isalnum(c) || c == '-' || c == '_' || c == '.' || c == '~') encoded += c;
            else if (c == ' ') encoded += '+';
            else encoded += fmt::format("%{:02X}", c);
        }
        return encoded;
    }

    void searchGitHub(std::string const& query) {
        m_listContainer->removeAllChildrenWithCleanup(true);
        m_results.clear();
        m_page = 0;

        if (m_statusLabel) m_statusLabel->setString("Searching GitHub...");

        std::string filter = "+-org:geode-sdk+fork:false+language:C++";
        std::string qParam = query.empty() ? ("geode" + filter) : (urlEncode(query) + "+geode" + filter);
        std::string apiUrl = std::string("https://") + "api." + "github." + "com" +
            "/search/repositories?q=" + qParam + "&sort=updated&per_page=50";

        auto req = web::WebRequest();
        req.userAgent("Universal-Geode-Rejects-AVtherix");

        m_listener.spawn(req.get(apiUrl), [this](web::WebResponse res) {
            if (!res.ok()) {
                if (m_statusLabel) m_statusLabel->setString("Offline or rate-limited. Try again soon.");
                return;
            }
            auto jsonRes = res.json();
            if (!jsonRes) return;
            auto itemsRes = jsonRes.unwrap()["items"].asArray();
            if (!itemsRes) return;

            for (auto const& repo : itemsRes.unwrap()) {
                std::string name = repo["name"].asString().unwrapOr("");
                std::string author = repo["owner"]["login"].asString().unwrapOr("Unknown");
                std::string fullName = repo["full_name"].asString().unwrapOr("");
                std::string desc = repo["description"].asString().unwrapOr("No description.");
                std::string branch = repo["default_branch"].asString().unwrapOr("main");
                std::string htmlUrl = repo["html_url"].asString().unwrapOr("");

                if (!name.empty() && !htmlUrl.empty()) {
                    m_results.push_back({name, author, fullName, desc, branch, htmlUrl + "/actions", htmlUrl + "/releases"});
                }
            }
            this->renderPage();
        });
    }
    void renderPage() {
        m_listContainer->removeAllChildrenWithCleanup(true);
        int totalResults = (int)m_results.size();
        int startIdx = m_page * ITEMS_PER_PAGE;
        float startY = m_size.height - 96.f;

        for (int i = 0; i < ITEMS_PER_PAGE; ++i) {
            int idx = startIdx + i;
            if (idx >= totalResults) break;

            auto const& mod = m_results[idx];
            float rowY = startY - (i * 38.f);

            auto titleLabel = CCLabelBMFont::create(fmt::format("{} (by {})", mod.name, mod.author).c_str(), "goldFont.fnt");
            titleLabel->setScale(0.36f);
            titleLabel->setAnchorPoint({0.f, 0.5f});
            titleLabel->setPosition({14.f, rowY + 7.f});
            m_listContainer->addChild(titleLabel);

            std::string shortDesc = mod.description.size() > 30 ? mod.description.substr(0, 27) + "..." : mod.description;
            auto descLabel = CCLabelBMFont::create(shortDesc.c_str(), "chatFont.fnt");
            descLabel->setScale(0.44f);
            descLabel->setAnchorPoint({0.f, 0.5f});
            descLabel->setPosition({14.f, rowY - 8.f});
            m_listContainer->addChild(descLabel);

            auto rowMenu = CCMenu::create();
            rowMenu->setPosition({0.f, 0.f});
            m_listContainer->addChild(rowMenu);

            auto infoSpr = CCSprite::createWithSpriteFrameName("GJ_infoIcon_001.png");
            infoSpr->setScale(0.62f);
            auto infoBtn = CCMenuItemSpriteExtra::create(infoSpr, this, menu_selector(GitHubDirectoryPopup::onOpenInfo));
            infoBtn->setTag(idx);
            infoBtn->setPosition({m_size.width - 178.f, rowY});
            rowMenu->addChild(infoBtn);

            auto instSpr = ButtonSprite::create("Install", "goldFont.fnt", "GJ_button_01.png", 0.7f);
            instSpr->setScale(0.39f);
            auto instBtn = CCMenuItemSpriteExtra::create(instSpr, this, menu_selector(GitHubDirectoryPopup::onInstallClicked));
            instBtn->setTag(idx);
            instBtn->setPosition({m_size.width - 138.f, rowY});
            rowMenu->addChild(instBtn);

            auto relSpr = ButtonSprite::create("In Release", "goldFont.fnt", "GJ_button_02.png", 0.7f);
            relSpr->setScale(0.39f);
            auto relBtn = CCMenuItemSpriteExtra::create(relSpr, this, menu_selector(GitHubDirectoryPopup::onOpenReleases));
            relBtn->setTag(idx);
            relBtn->setPosition({m_size.width - 86.f, rowY});
            rowMenu->addChild(relBtn);

            auto actSpr = ButtonSprite::create("In Action", "goldFont.fnt", "GJ_button_05.png", 0.7f);
            actSpr->setScale(0.39f);
            auto actBtn = CCMenuItemSpriteExtra::create(actSpr, this, menu_selector(GitHubDirectoryPopup::onOpenActions));
            actBtn->setTag(idx);
            actBtn->setPosition({m_size.width - 32.f, rowY});
            rowMenu->addChild(actBtn);
        }

        if (m_statusLabel) {
            if (m_results.empty()) m_statusLabel->setString("No matching GitHub mods found.");
            else {
                int totalPages = (totalResults + ITEMS_PER_PAGE - 1) / ITEMS_PER_PAGE;
                m_statusLabel->setString(fmt::format("Showing {} mods (Page {}/{})", totalResults, m_page + 1, totalPages).c_str());
            }
        }
    }

    void onInstallClicked(CCObject* sender) {
        int idx = sender->getTag();
        if (idx < 0 || idx >= (int)m_results.size()) return;
        auto mod = m_results[idx];

        if (m_statusLabel) m_statusLabel->setString(fmt::format("Checking latest version for {}...", mod.name).c_str());

        std::string releaseApi = std::string("https://") + "api." + "github." + "com/repos/" + mod.fullName + "/releases/latest";
        auto req = web::WebRequest();
        req.userAgent("Universal-Geode-Rejects-AVtherix");

        m_installMetaListener.spawn(req.get(releaseApi), [this, mod](web::WebResponse res) {
            if (!res.ok()) {
                FLAlertLayer::create("No Direct Release", "This mod has no published GitHub Release yet. Tap 'In Action' to grab a build artifact in your browser!", "OK")->show();
                return;
            }
            auto jsonRes = res.json();
            if (!jsonRes) return;
            auto obj = jsonRes.unwrap();

            std::string latestVersion = obj["tag_name"].asString().unwrapOr("Unknown Version");
            auto assetsRes = obj["assets"].asArray();
            if (!assetsRes) return;

            std::string chosenUrl;
            std::string chosenName;
            std::string platTag = GEODE_PLATFORM_SHORT_IDENTIFIER;

            for (auto const& asset : assetsRes.unwrap()) {
                std::string aName = asset["name"].asString().unwrapOr("");
                std::string aUrl = asset["browser_download_url"].asString().unwrapOr("");
                if (toLowerStr(aName).ends_with(".geode") && !aUrl.empty()) {
                    if (chosenUrl.empty() || toLowerStr(aName).find(toLowerStr(platTag)) != std::string::npos) {
                        chosenUrl = aUrl;
                        chosenName = aName;
                    }
                }
            }

            if (chosenUrl.empty()) {
                FLAlertLayer::create("No .geode File", "No .geode file found in the latest release. Try 'In Action' instead!", "OK")->show();
                return;
            }

            if (m_statusLabel) m_statusLabel->setString(fmt::format("Found {} ({})", mod.name, latestVersion).c_str());

            createQuickPopup(
                "Latest Version Found!",
                fmt::format("Mod: <cy>{}</c>\nLatest Version: <cg>{}</c>\nFile: <cj>{}</c>\n\nDownload and install into your Geode mods folder?", mod.name, latestVersion, chosenName),
                "Cancel", "Download",
                [this, chosenUrl, chosenName, latestVersion](auto, bool btn2) {
                    if (!btn2) return;
                    if (m_statusLabel) m_statusLabel->setString(fmt::format("Downloading {} ({})...", chosenName, latestVersion).c_str());

                    auto dlReq = web::WebRequest();
                    dlReq.userAgent("Universal-Geode-Rejects-AVtherix");
                    m_installFileListener.spawn(dlReq.get(chosenUrl), [this, chosenName, latestVersion](web::WebResponse dlRes) {
                        if (!dlRes.ok()) {
                            FLAlertLayer::create("Download Failed", "Could not download the .geode file from GitHub.", "OK")->show();
                            return;
                        }
                        auto savePath = dirs::getModsDir() / chosenName;
                        auto writeRes = file::writeBinary(savePath, dlRes.data());
                        if (!writeRes) {
                            FLAlertLayer::create("Save Failed", "Could not save file into Geode's mods folder.", "OK")->show();
                            return;
                        }
                        if (m_statusLabel) m_statusLabel->setString(fmt::format("Installed {} ({})!", chosenName, latestVersion).c_str());
                        createQuickPopup(
                            "Mod Installed!",
                            fmt::format("Saved <cg>{}</c> (<cy>{}</c>) directly into your Geode mods folder!\n\nRestart Geometry Dash now to load it?", chosenName, latestVersion),
                            "Later", "Restart Now",
                            [](auto, bool restartBtn) {
                                if (restartBtn) utils::game::restart();
                            }
                        );
                    });
                }
            );
        });
    }

    void onOpenInfo(CCObject* sender) {
        int idx = sender->getTag();
        if (idx < 0 || idx >= (int)m_results.size()) return;
        auto mod = m_results[idx];

        if (m_statusLabel) m_statusLabel->setString("Checking mod.json platforms...");

        std::string rawModJsonUrl = std::string("https://") + "raw.githubusercontent." + "com/" +
            mod.fullName + "/" + mod.defaultBranch + "/mod.json";

        auto req = web::WebRequest();
        req.userAgent("Universal-Geode-Rejects-AVtherix");

        m_infoListener.spawn(req.get(rawModJsonUrl), [this, mod](web::WebResponse res) {
            std::string platforms = "Unknown (check repo)";
            std::string geodeVer = "Unknown";

            if (res.ok()) {
                if (auto jsonRes = res.json()) {
                    auto obj = jsonRes.unwrap();
                    geodeVer = obj["geode"].asString().unwrapOr("Unknown");

                    if (obj["gd"].isString()) {
                        platforms = fmt::format("All Platforms (GD {})", obj["gd"].asString().unwrapOr("*"));
                    } else if (obj["gd"].isObject()) {
                        StringList list;
                        if (obj["gd"].contains("android")) list.push_back("Android (" + obj["gd"]["android"].asString().unwrapOr("*") + ")");
                        if (obj["gd"].contains("ios")) list.push_back("iOS (" + obj["gd"]["ios"].asString().unwrapOr("*") + ")");
                        if (obj["gd"].contains("win")) list.push_back("Windows (" + obj["gd"]["win"].asString().unwrapOr("*") + ")");
                        if (obj["gd"].contains("mac")) list.push_back("macOS (" + obj["gd"]["mac"].asString().unwrapOr("*") + ")");
                        if (!list.empty()) {
                            platforms = "";
                            for (size_t i = 0; i < list.size(); ++i) platforms += (i > 0 ? ", " : "") + list[i];
                        }
                    }
                }
            }

            std::string body = fmt::format(
                "Author: {}\nGeode SDK: {}\nPlatforms: {}\n\n{}",
                mod.author, geodeVer, platforms, mod.description
            );

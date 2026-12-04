#include <Geode/Geode.hpp>
#include <Geode/modify/MenuLayer.hpp>
#include <Geode/ui/Popup.hpp>
#include <Geode/ui/TextInput.hpp>
#include <Geode/utils/web.hpp>
#include <algorithm>
#include <cctype>

using namespace geode::prelude;

struct GitHubRepoEntry {
    std::string name;
    std::string author;
    std::string fullName;
    std::string description;
    std::string defaultBranch;
    std::string actionUrl;
    std::string releaseUrl;
    bool hasRelease = false;
    bool hasAction = false;
    bool hasRequiredFiles = false;
    bool checkedRelease = false;
    bool checkedAction = false;
    bool checkedFiles = false;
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
    std::vector<std::unique_ptr<async::TaskHolder<web::WebResponse>>> m_checkHolders;
    std::vector<GitHubRepoEntry> m_pending;
    std::vector<GitHubRepoEntry> m_results;
    int m_page = 0;
    int m_searchSession = 0;
    static constexpr int ITEMS_PER_PAGE = 4;

    bool init() {
        if (!Popup::init(430.f, 270.f)) return false;
        this->setTitle("Geode Mods not on Geode");

        m_searchInput = TextInput::create(260.f, "Search GitHub mods...");
        m_searchInput->setPosition({160.f, m_size.height - 50.f});
        m_mainLayer->addChild(m_searchInput);

        auto searchMenu = CCMenu::create();
        searchMenu->setPosition({0.f, 0.f});
        m_mainLayer->addChild(searchMenu);

        auto searchSpr = ButtonSprite::create("Search", "goldFont.fnt", "GJ_button_01.png", 0.7f);
        searchSpr->setScale(0.65f);
        auto searchBtn = CCMenuItemSpriteExtra::create(searchSpr, this, menu_selector(GitHubDirectoryPopup::onSearchClicked));
        searchBtn->setPosition({350.f, m_size.height - 50.f});
        searchMenu->addChild(searchBtn);

        m_statusLabel = CCLabelBMFont::create("Loading verified mods...", "chatFont.fnt");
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
        m_pending.clear();
        m_checkHolders.clear();
        m_page = 0;
        m_searchSession++;
        int session = m_searchSession;

        if (m_statusLabel) m_statusLabel->setString("Searching & verifying mod files...");

        std::string filter = "+-org:geode-sdk+fork:false+language:C++";
        std::string qParam = query.empty() ? ("geode" + filter) : (urlEncode(query) + "+geode" + filter);
        std::string apiUrl = std::string("https://") + "api." + "github." + "com" +
            "/search/repositories?q=" + qParam + "&sort=updated&per_page=15";

        auto req = web::WebRequest();
        req.userAgent("Geode-Mods-Not-On-Geode-AVtherix");

        m_listener.spawn(req.get(apiUrl), [this, session](web::WebResponse res) {
            if (session != m_searchSession) return;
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
                    m_pending.push_back({name, author, fullName, desc, branch, htmlUrl + "/actions", htmlUrl + "/releases", false, false, false, false, false, false});
                }
            }

            if (m_pending.empty()) {
                if (m_statusLabel) m_statusLabel->setString("No matching GitHub mods found.");
                return;
            }

            for (size_t i = 0; i < m_pending.size(); ++i) {
                this->verifyRepoDownloads(i, session);
            }
        });
    }
    void verifyRepoDownloads(size_t idx, int session) {
        std::string fullName = m_pending[idx].fullName;
        std::string branch = m_pending[idx].defaultBranch;
        std::string baseApi = std::string("https://") + "api." + "github." + "com/repos/" + fullName;

        // 1. Check Releases
        auto relHolder = std::make_unique<async::TaskHolder<web::WebResponse>>();
        auto relReq = web::WebRequest();
        relReq.userAgent("Geode-Mods-Not-On-Geode-AVtherix");
        relHolder->spawn(relReq.get(baseApi + "/releases?per_page=1"), [this, idx, session](web::WebResponse res) {
            if (session != m_searchSession || idx >= m_pending.size()) return;
            if (res.ok()) {
                if (auto json = res.json()) {
                    if (auto arr = json.unwrap().asArray()) {
                        m_pending[idx].hasRelease = !arr.unwrap().empty();
                    }
                }
            }
            m_pending[idx].checkedRelease = true;
            this->finalizeRepoCheck(idx);
        });
        m_checkHolders.push_back(std::move(relHolder));

        // 2. Check Actions Artifacts
        auto actHolder = std::make_unique<async::TaskHolder<web::WebResponse>>();
        auto actReq = web::WebRequest();
        actReq.userAgent("Geode-Mods-Not-On-Geode-AVtherix");
        actHolder->spawn(actReq.get(baseApi + "/actions/artifacts?per_page=1"), [this, idx, session](web::WebResponse res) {
            if (session != m_searchSession || idx >= m_pending.size()) return;
            if (res.ok()) {
                if (auto json = res.json()) {
                    int count = json.unwrap()["total_count"].asInt().unwrapOr(0);
                    m_pending[idx].hasAction = (count > 0);
                }
            }
            m_pending[idx].checkedAction = true;
            this->finalizeRepoCheck(idx);
        });
        m_checkHolders.push_back(std::move(actHolder));

        // 3. Check for mod.json, .cpp file, and .github/workflows/*.yml
        auto treeHolder = std::make_unique<async::TaskHolder<web::WebResponse>>();
        auto treeReq = web::WebRequest();
        treeReq.userAgent("Geode-Mods-Not-On-Geode-AVtherix");
        treeHolder->spawn(treeReq.get(baseApi + "/git/trees/" + branch + "?recursive=1"), [this, idx, session](web::WebResponse res) {
            if (session != m_searchSession || idx >= m_pending.size()) return;
            if (res.ok()) {
                if (auto json = res.json()) {
                    if (auto treeArr = json.unwrap()["tree"].asArray()) {
                        bool hasModJson = false;
                        bool hasCpp = false;
                        bool hasWorkflow = false;
                        for (auto const& item : treeArr.unwrap()) {
                            std::string path = toLowerStr(item["path"].asString().unwrapOr(""));
                            if (path == "mod.json") hasModJson = true;
                            if (path.ends_with(".cpp")) hasCpp = true;
                            if (path.starts_with(".github/workflows/") && (path.ends_with(".yml") || path.ends_with(".yaml"))) {
                                hasWorkflow = true;
                            }
                        }
                        m_pending[idx].hasRequiredFiles = (hasModJson && hasCpp && hasWorkflow);
                    }
                }
            }
            m_pending[idx].checkedFiles = true;
            this->finalizeRepoCheck(idx);
        });
        m_checkHolders.push_back(std::move(treeHolder));
    }

    void finalizeRepoCheck(size_t idx) {
        auto const& entry = m_pending[idx];
        if (!entry.checkedRelease || !entry.checkedAction || !entry.checkedFiles) return;

        if (entry.hasRequiredFiles && (entry.hasRelease || entry.hasAction)) {
            m_results.push_back(entry);
            this->renderPage();
        } else if (m_results.empty() && m_statusLabel) {
            m_statusLabel->setString("Filtering repos for mod.json + cpp + build.yml...");
        }
    }

    void renderPage() {
        m_listContainer->removeAllChildrenWithCleanup(true);
        int totalResults = (int)m_results.size();
        int startIdx = m_page * ITEMS_PER_PAGE;
        float startY = m_size.height - 88.f;

        for (int i = 0; i < ITEMS_PER_PAGE; ++i) {
            int idx = startIdx + i;
            if (idx >= totalResults) break;

            auto const& mod = m_results[idx];
            float rowY = startY - (i * 40.f);

            auto titleLabel = CCLabelBMFont::create(fmt::format("{} (by {})", mod.name, mod.author).c_str(), "goldFont.fnt");
            titleLabel->setScale(0.38f);
            titleLabel->setAnchorPoint({0.f, 0.5f});
            titleLabel->setPosition({16.f, rowY + 7.f});
            m_listContainer->addChild(titleLabel);

            std::string shortDesc = mod.description.size() > 36 ? mod.description.substr(0, 33) + "..." : mod.description;
            auto descLabel = CCLabelBMFont::create(shortDesc.c_str(), "chatFont.fnt");
            descLabel->setScale(0.46f);
            descLabel->setAnchorPoint({0.f, 0.5f});
            descLabel->setPosition({16.f, rowY - 8.f});
            m_listContainer->addChild(descLabel);

            auto rowMenu = CCMenu::create();
            rowMenu->setPosition({0.f, 0.f});
            m_listContainer->addChild(rowMenu);

            auto infoSpr = CCSprite::createWithSpriteFrameName("GJ_infoIcon_001.png");
            infoSpr->setScale(0.68f);
            auto infoBtn = CCMenuItemSpriteExtra::create(infoSpr, this, menu_selector(GitHubDirectoryPopup::onOpenInfo));
            infoBtn->setTag(idx);
            infoBtn->setPosition({m_size.width - 134.f, rowY});
            rowMenu->addChild(infoBtn);

            const char* relBg = mod.hasRelease ? "GJ_button_01.png" : "GJ_button_04.png";
            auto relSpr = ButtonSprite::create("In Release", "goldFont.fnt", relBg, 0.7f);
            relSpr->setScale(0.42f);
            auto relBtn = CCMenuItemSpriteExtra::create(relSpr, this, menu_selector(GitHubDirectoryPopup::onOpenReleases));
            relBtn->setTag(idx);
            relBtn->setEnabled(mod.hasRelease);
            relBtn->setPosition({m_size.width - 88.f, rowY});
            rowMenu->addChild(relBtn);

            const char* actBg = mod.hasAction ? "GJ_button_02.png" : "GJ_button_04.png";
            auto actSpr = ButtonSprite::create("In Action", "goldFont.fnt", actBg, 0.7f);
            actSpr->setScale(0.42f);
            auto actBtn = CCMenuItemSpriteExtra::create(actSpr, this, menu_selector(GitHubDirectoryPopup::onOpenActions));
            actBtn->setTag(idx);
            actBtn->setEnabled(mod.hasAction);
            actBtn->setPosition({m_size.width - 34.f, rowY});
            rowMenu->addChild(actBtn);
        }

        if (m_statusLabel) {
            if (m_results.empty()) m_statusLabel->setString("No verified mods found.");
            else {
                int totalPages = (totalResults + ITEMS_PER_PAGE - 1) / ITEMS_PER_PAGE;
                m_statusLabel->setString(fmt::format("Showing {} verified mods (Page {}/{})", totalResults, m_page + 1, totalPages).c_str());
            }
        }
    }

    void onOpenInfo(CCObject* sender) {
        int idx = sender->getTag();
        if (idx < 0 || idx >= (int)m_results.size()) return;
        auto mod = m_results[idx];

        if (m_statusLabel) m_statusLabel->setString("Checking mod.json platforms...");

        std::string rawModJsonUrl = std::string("https://") + "raw.githubusercontent." + "com/" +
            mod.fullName + "/" + mod.defaultBranch + "/mod.json";

        auto req = web::WebRequest();
        req.userAgent("Geode-Mods-Not-On-Geode-AVtherix");

        m_infoListener.spawn(req.get(rawModJsonUrl), [this, mod](web::WebResponse res) {
            std::string platforms = "Unknown";
            std::string geodeVer = "Unknown";

            if (res.ok()) {
                if (auto jsonRes = res.json()) {
                    auto obj = jsonRes.unwrap();
                    geodeVer = obj["geode"].asString().unwrapOr("Unknown");

                    if (obj["gd"].isString()) {
                        platforms = fmt::format("All Platforms (GD {})", obj["gd"].asString().unwrapOr("*"));
                    } else if (obj["gd"].isObject()) {
                        std::vector<std::string> list;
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
                "Author: {}\nGeode SDK: {}\nPlatforms: {}\nVerified: mod.json + .cpp + build.yml\n\n{}",
                mod.author, geodeVer, platforms, mod.description
            );
            FLAlertLayer::create(mod.name.c_str(), body, "OK")->show();
        });
    }

    void onSearchClicked(CCObject*) {
        this->searchGitHub(m_searchInput ? m_searchInput->getString() : "");
    }
    void onPrevPage(CCObject*) {
        if (m_page > 0) { m_page--; this->renderPage(); }
    }
    void onNextPage(CCObject*) {
        if ((m_page + 1) * ITEMS_PER_PAGE < (int)m_results.size()) { m_page++; this->renderPage(); }
}
    void onOpenInfo(CCObject* sender) {
        int idx = sender->getTag();
        if (idx < 0 || idx >= (int)m_results.size()) return;
        auto mod = m_results[idx];

        if (m_statusLabel) m_statusLabel->setString("Checking mod.json platforms...");

        std::string rawModJsonUrl = std::string("https://") + "raw.githubusercontent." + "com/" +
            mod.fullName + "/" + mod.defaultBranch + "/mod.json";

        auto req = web::WebRequest();
        req.userAgent("Geode-Mods-Not-On-Geode-AVtherix");

        m_infoListener.spawn(req.get(rawModJsonUrl), [this, mod](web::WebResponse res) {
            std::string platforms = "Unknown";
            std::string geodeVer = "Unknown";

            if (res.ok()) {
                if (auto jsonRes = res.json()) {
                    auto obj = jsonRes.unwrap();
                    geodeVer = obj["geode"].asString().unwrapOr("Unknown");

                    if (obj["gd"].isString()) {
                        platforms = fmt::format("All Platforms (GD {})", obj["gd"].asString().unwrapOr("*"));
                    } else if (obj["gd"].isObject()) {
                        std::vector<std::string> list;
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
                "Author: {}\nGeode SDK: {}\nPlatforms: {}\nVerified: mod.json + .cpp + build.yml\n\n{}",
                mod.author, geodeVer, platforms, mod.description
            );
            FLAlertLayer::create(mod.name.c_str(), body, "OK")->show();
        });
    }

    void onSearchClicked(CCObject*) {
        this->searchGitHub(m_searchInput ? m_searchInput->getString() : "");
    }
    void onPrevPage(CCObject*) {
        if (m_page > 0) { m_page--; this->renderPage(); }
    }
    void onNextPage(CCObject*) {
        if ((m_page + 1) * ITEMS_PER_PAGE < (int)m_results.size()) { m_page++; this->renderPage(); }
    }
    void onOpenReleases(CCObject* sender) {
        int idx = sender->getTag();
        if (idx >= 0 && idx < (int)m_results.size() && m_results[idx].hasRelease) {
            web::openLinkInBrowser(m_results[idx].releaseUrl);
        }
    }
    void onOpenActions(CCObject* sender) {
        int idx = sender->getTag();
        if (idx >= 0 && idx < (int)m_results.size() && m_results[idx].hasAction) {
            web::openLinkInBrowser(m_results[idx].actionUrl);
        }
    }

public:
    static GitHubDirectoryPopup* create() {
        auto ret = new GitHubDirectoryPopup();
        if (ret && ret->init()) { ret->autorelease(); return ret; }
        CC_SAFE_DELETE(ret);
        return nullptr;
    }
};

class $modify(MyMenuLayer, MenuLayer) {
    bool init() {
        if (!MenuLayer::init()) return false;
        auto winSize = CCDirector::get()->getWinSize();
        auto btnSpr = ButtonSprite::create("GitHub", "goldFont.fnt", "GJ_button_01.png", 0.7f);
        btnSpr->setScale(0.65f);
        auto myButton = CCMenuItemSpriteExtra::create(btnSpr, this, menu_selector(MyMenuLayer::onOpenDirectory));
        auto menu = CCMenu::create();
        menu->setPosition({winSize.width - 42.f, winSize.height / 2.f + 55.f});
        menu->addChild(myButton);
        this->addChild(menu, 999);
        return true;
    }
    void onOpenDirectory(CCObject*) {
        GitHubDirectoryPopup::create()->show();
    }
};

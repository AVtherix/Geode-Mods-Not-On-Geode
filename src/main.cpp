#include <Geode/Geode.hpp>
#include <Geode/modify/MenuLayer.hpp>
#include <Geode/ui/Popup.hpp>
#include <Geode/ui/TextInput.hpp>
#include <Geode/utils/web.hpp>
#include <cctype>

using namespace geode::prelude;

struct GitHubRepoEntry {
    std::string name;
    std::string author;
    std::string description;
    std::string releaseUrl;
};

class GitHubDirectoryPopup : public geode::Popup {
protected:
    TextInput* m_searchInput = nullptr;
    CCLayer* m_listContainer = nullptr;
    CCLabelBMFont* m_statusLabel = nullptr;
    std::vector<GitHubRepoEntry> m_results;
    int m_page = 0;
    static constexpr int ITEMS_PER_PAGE = 4;

    bool init() {
        if (!Popup::init(390.f, 270.f)) return false;

        this->setTitle("Geode Mods not on Geode");

        // Search Bar
        m_searchInput = TextInput::create(230.f, "Search GitHub mods...");
        m_searchInput->setPosition({145.f, m_size.height - 50.f});
        m_mainLayer->addChild(m_searchInput);

        // Search Button
        auto searchMenu = CCMenu::create();
        searchMenu->setPosition({0.f, 0.f});
        m_mainLayer->addChild(searchMenu);

        auto searchSpr = ButtonSprite::create("Search", "goldFont.fnt", "GJ_button_01.png", 0.7f);
        searchSpr->setScale(0.65f);
        auto searchBtn = CCMenuItemSpriteExtra::create(
            searchSpr,
            this,
            menu_selector(GitHubDirectoryPopup::onSearchClicked)
        );
        searchBtn->setPosition({315.f, m_size.height - 50.f});
        searchMenu->addChild(searchBtn);

        // Status text
        m_statusLabel = CCLabelBMFont::create("Loading mods from GitHub...", "chatFont.fnt");
        m_statusLabel->setScale(0.55f);
        m_statusLabel->setPosition({m_size.width / 2.f, 18.f});
        m_mainLayer->addChild(m_statusLabel);

        // Page buttons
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

        // Automatically load latest Geode mods on GitHub when opened
        this->searchGitHub("");
        return true;
    }

    std::string urlEncode(std::string const& str) {
        std::string encoded;
        for (unsigned char c : str) {
            if (std::isalnum(c) || c == '-' || c == '_' || c == '.' || c == '~') {
                encoded += c;
            } else if (c == ' ') {
                encoded += '+';
            } else {
                encoded += fmt::format("%{:02X}", c);
            }
        }
        return encoded;
    }

    void searchGitHub(std::string const& query) {
        m_listContainer->removeAllChildrenWithCleanup(true);
        m_results.clear();
        m_page = 0;

        if (m_statusLabel) {
            m_statusLabel->setString("Searching GitHub...");
        }

        std::string qParam = "topic:geode-mod";
        if (!query.empty()) {
            qParam = urlEncode(query) + "+topic:geode-mod";
        }

        std::string apiUrl = std::string("https://") + "api." + "github." + "com" +
            "/search/repositories?q=" + qParam +
            "&sort=updated&per_page=40";

        Ref<GitHubDirectoryPopup> self = this;
        auto req = web::WebRequest();
        req.userAgent("Geode-Mods-Not-On-Geode-AVtherix");

        req.get(apiUrl).listen([self](web::WebResponse* res) {
            if (!res->ok()) {
                if (self->m_statusLabel) {
                    self->m_statusLabel->setString("Offline or GitHub rate-limited. Try again soon.");
                }
                return;
            }

            auto jsonRes = res->json();
            if (!jsonRes) {
                if (self->m_statusLabel) {
                    self->m_statusLabel->setString("Failed to read GitHub response.");
                }
                return;
            }

            auto itemsRes = jsonRes.unwrap()["items"].asArray();
            if (!itemsRes) return;

            for (auto const& repo : itemsRes.unwrap()) {
                std::string name = repo["name"].asString().unwrapOr("");
                std::string author = repo["owner"]["login"].asString().unwrapOr("Unknown");
                std::string desc = repo["description"].asString().unwrapOr("No description provided.");
                std::string htmlUrl = repo["html_url"].asString().unwrapOr("");

                if (!name.empty() && !htmlUrl.empty()) {
                    self->m_results.push_back({
                        name,
                        author,
                        desc,
                        htmlUrl + "/releases"
                    });
                }
            }

            if (self->m_statusLabel) {
                if (self->m_results.empty()) {
                    self->m_statusLabel->setString("No matching GitHub mods found.");
                } else {
                    self->m_statusLabel->setString(
                        fmt::format("Found {} mods on GitHub (Page 1)", self->m_results.size()).c_str()
                    );
                }
            }

            self->renderPage();
        });
    }

    void renderPage() {
        m_listContainer->removeAllChildrenWithCleanup(true);

        int startIdx = m_page * ITEMS_PER_PAGE;
        float startY = m_size.height - 88.f;

        for (int i = 0; i < ITEMS_PER_PAGE; ++i) {
            int idx = startIdx + i;
            if (idx >= static_cast<int>(m_results.size())) break;

            auto const& mod = m_results[idx];
            float rowY = startY - (i * 40.f);

            auto titleLabel = CCLabelBMFont::create(
                fmt::format("{} (by {})", mod.name, mod.author).c_str(),
                "goldFont.fnt"
            );
            titleLabel->setScale(0.43f);
            titleLabel->setAnchorPoint({0.f, 0.5f});
            titleLabel->setPosition({22.f, rowY + 7.f});
            m_listContainer->addChild(titleLabel);

            std::string shortDesc = mod.description;
            if (shortDesc.size() > 55) {
                shortDesc = shortDesc.substr(0, 52) + "...";
            }

            auto descLabel = CCLabelBMFont::create(shortDesc.c_str(), "chatFont.fnt");
            descLabel->setScale(0.50f);
            descLabel->setAnchorPoint({0.f, 0.5f});
            descLabel->setPosition({22.f, rowY - 8.f});
            m_listContainer->addChild(descLabel);

            auto btnSpr = ButtonSprite::create("Releases", "goldFont.fnt", "GJ_button_01.png", 0.7f);
            btnSpr->setScale(0.55f);
            auto btn = CCMenuItemSpriteExtra::create(
                btnSpr,
                this,
                menu_selector(GitHubDirectoryPopup::onOpenGitHub)
            );
            btn->setTag(idx);

            auto rowMenu = CCMenu::create();
            rowMenu->setPosition({m_size.width - 54.f, rowY});
            rowMenu->addChild(btn);
            m_listContainer->addChild(rowMenu);
        }

        if (m_statusLabel && !m_results.empty()) {
            int totalPages = (static_cast<int>(m_results.size()) + ITEMS_PER_PAGE - 1) / ITEMS_PER_PAGE;
            m_statusLabel->setString(
                fmt::format("Showing {} mods (Page {}/{})", m_results.size(), m_page + 1, totalPages).c_str()
            );
        }
    }

    void onSearchClicked(CCObject*) {
        std::string q = m_searchInput ? m_searchInput->getString() : "";
        this->searchGitHub(q);
    }

    void onPrevPage(CCObject*) {
        if (m_page > 0) {
            m_page--;
            this->renderPage();
        }
    }

    void onNextPage(CCObject*) {
        if ((m_page + 1) * ITEMS_PER_PAGE < static_cast<int>(m_results.size())) {
            m_page++;
            this->renderPage();
        }
    }

    void onOpenGitHub(CCObject* sender) {
        int idx = sender->getTag();
        if (idx >= 0 && idx < static_cast<int>(m_results.size())) {
            web::openLinkInBrowser(m_results[idx].releaseUrl);
        }
    }

public:
    static GitHubDirectoryPopup* create() {
        auto ret = new GitHubDirectoryPopup();
        if (ret && ret->init()) {
            ret->autorelease();
            return ret;
        }
        CC_SAFE_DELETE(ret);
        return nullptr;
    }
};

class $modify(MyMenuLayer, MenuLayer) {
    bool init() {
        if (!MenuLayer::init()) return false;

        log::info("Geode Mods not on Geode: MenuLayer::init loaded!");

        auto winSize = CCDirector::sharedDirector()->getWinSize();

        auto spr = CCSprite::createWithSpriteFrameName("GJ_plusBtn_001.png");
        if (!spr) {
            spr = CCSprite::createWithSpriteFrameName("GJ_playBtn2_001.png");
        }
        spr->setScale(0.75f);

        auto myButton = CCMenuItemSpriteExtra::create(
            spr,
            this,
            menu_selector(MyMenuLayer::onOpenDirectory)
        );

        auto menu = CCMenu::create();
        menu->setID("github-mod-directory-menu"_spr);
        menu->setPosition({winSize.width - 35.f, winSize.height / 2.f + 55.f});
        menu->addChild(myButton);
        this->addChild(menu, 999);

        return true;
    }

    void onOpenDirectory(CCObject*) {
        GitHubDirectoryPopup::create()->show();
    }
};

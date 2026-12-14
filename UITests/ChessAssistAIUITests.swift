import XCTest

final class ChessAssistAIUITests: XCTestCase {
    override func setUp() {
        continueAfterFailure = false
    }

    func testLaunchAndTabs() {
        let app = XCUIApplication()
        app.launch()
        for tab in ["Home", "Live", "Play", "Analyze", "More"] {
            app.tabBars.buttons[tab].tap()
            XCTAssertTrue(app.navigationBars[tab].waitForExistence(timeout: 5), "\(tab) screen did not appear")
        }
    }

    func testTwoPlayerGameAndPGNExport() {
        let app = XCUIApplication()
        app.launch()
        app.tabBars.buttons["Play"].tap()
        // Black: switch the default Human AI to Human for a deterministic test.
        let blackPicker = app.buttons.matching(NSPredicate(format: "label CONTAINS 'Human AI'")).firstMatch
        if blackPicker.waitForExistence(timeout: 3) {
            blackPicker.tap()
            app.buttons["Human"].firstMatch.tap()
        }
        app.buttons["startGameButton"].tap()
        let e2 = app.otherElements["square-e2"]
        XCTAssertTrue(e2.waitForExistence(timeout: 5))
        e2.tap()
        app.otherElements["square-e4"].tap()
        XCTAssertTrue(app.staticTexts["1. e4"].waitForExistence(timeout: 5))
        XCTAssertTrue(app.buttons["exportPGN"].exists)
    }

    func testLiveSessionsShowPolicy() {
        let app = XCUIApplication()
        app.launch()
        app.tabBars.buttons["Live"].tap()
        XCTAssertTrue(app.staticTexts["Recording only: no assistance"].firstMatch.waitForExistence(timeout: 5))
    }

    func testEnginesAndSettingsScreens() {
        let app = XCUIApplication()
        app.launch()
        app.tabBars.buttons["More"].tap()
        app.buttons["enginesLink"].tap()
        XCTAssertTrue(app.navigationBars["Engines"].waitForExistence(timeout: 5))
        XCTAssertTrue(app.staticTexts["Komodo Dragon 3.3"].exists || app.staticTexts["KOMODO DRAGON 3.3"].exists)
        app.navigationBars.buttons.firstMatch.tap()
        app.buttons["settingsLink"].tap()
        XCTAssertTrue(app.navigationBars["Settings"].waitForExistence(timeout: 5))
    }

    func testAnalyzeLoadsFEN() {
        let app = XCUIApplication()
        app.launch()
        app.tabBars.buttons["Analyze"].tap()
        let field = app.textFields["positionInput"]
        XCTAssertTrue(field.waitForExistence(timeout: 5))
        field.tap()
        field.typeText("8/8/8/4k3/8/8/4P3/4K3 w - - 0 1")
        app.buttons["Load"].tap()
        XCTAssertTrue(app.otherElements["square-e2"].waitForExistence(timeout: 5))
    }
}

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
        let e2 = app.buttons["square-e2"]
        XCTAssertTrue(e2.waitForExistence(timeout: 5), "board squares are not exposed")
        e2.tap()
        app.buttons["square-e4"].tap()
        XCTAssertTrue(app.staticTexts["1. e4"].waitForExistence(timeout: 5))
        XCTAssertTrue(app.buttons["exportPGN"].exists)
        // Two people playing: the policy keeps the analysis overlay off.
        XCTAssertFalse(app.switches["overlayToggle"].exists)
    }

    func testOverlayIsOnByDefaultAgainstTheComputer() throws {
        let app = XCUIApplication()
        app.launch()
        app.tabBars.buttons["Play"].tap()
        let start = app.buttons["startGameButton"]
        // The setup form is a lazy list: scroll until the start button is built.
        var swipes = 0
        while !start.exists && swipes < 6 {
            app.swipeUp()
            swipes += 1
        }
        XCTAssertTrue(start.waitForExistence(timeout: 5))
        try XCTSkipUnless(start.isEnabled, "no computer opponent available in this build")
        start.tap()
        let toggle = app.switches["overlayToggle"]
        XCTAssertTrue(toggle.waitForExistence(timeout: 5))
        XCTAssertEqual(toggle.value as? String, "1")
        // In a plain stack only the switch itself reacts, and it sits at the trailing edge of the row.
        toggle.coordinate(withNormalizedOffset: CGVector(dx: 0.95, dy: 0.5)).tap()
        let off = NSPredicate(format: "value == '0'")
        expectation(for: off, evaluatedWith: toggle)
        waitForExpectations(timeout: 5)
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
        // Komodo is the last engine in a long list: scroll until its section is on screen.
        let komodo = app.staticTexts.matching(NSPredicate(format: "label ==[c] 'Komodo Dragon 3.3'")).firstMatch
        var swipes = 0
        while !komodo.exists && swipes < 12 {
            app.swipeUp()
            swipes += 1
        }
        XCTAssertTrue(komodo.exists, "Komodo entry not found in the engine list")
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
        XCTAssertTrue(app.buttons["square-e2"].waitForExistence(timeout: 5))
        XCTAssertEqual(app.buttons["square-e2"].label, "e2, white pawn")
    }
}

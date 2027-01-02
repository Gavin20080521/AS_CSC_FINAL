// The checks of the window "What You Can Write" (docs/07-mac-app.md, section 3, step 24):
// `Calc --self-test help` runs only these. What its menu does is checked in SelfTestApp.swift.
import AppKit
import SwiftUI

extension SelfTestRun {
    func help() {
        let help = HelpState()
        for topic in HelpTopic.all where !topic.examples.isEmpty {
            let sheet = help.sheet(of: topic)
            let wrong = sheet.lines.indices.filter {
                let line = sheet.lines[$0]
                return !line.message.isEmpty || line.hint != nil
                    || !line.added.isEmpty
                    || (line.kind == .empty && topic.examples[$0].table == nil)
            }
            check(
                "\(topic.title): Calc reads all examples", wrong.isEmpty,
                wrong.map { "\(topic.examples[$0].typed): \(sheet.lines[$0].message)" }
                    .joined(separator: "; "))
            typeExamples(of: topic, sheet)
        }
        searchInHelp(help)
        openAsSheet()
    }

    /// What one sees in the window comes out if one types it key by key.
    private func typeExamples(of topic: HelpTopic, _ sheet: Sheet) {
        var tables = topic.saved
        tables.lines.removeAll { $0.table == nil }
        try? FileManager.default.createDirectory(at: folder, withIntermediateDirectories: true)
        try? JSONEncoder().encode(tables).write(to: folder.appendingPathComponent("Sheet.json"))
        open(nil)
        for example in topic.examples where example.table == nil {
            type(example.typed)
            pressReturn()
        }
        func seen(_ line: LineInfo) -> [String] {
            [line.resultText] + line.rows.map(\.text) + ["\(String(describing: line.formula))"]
        }
        let others = sheet.lines.indices.filter {
            guard let typed = model.lines[safe: $0] else { return true }
            return seen(typed) != seen(sheet.lines[$0])
        }
        check(
            "\(topic.title): typed key by key, they are the same", others.isEmpty,
            others.map {
                "\(topic.examples[$0].typed) gives \(texts[safe: $0] ?? "no line"), "
                    + "\(model.lines[safe: $0].map(seen) ?? [])"
            }.joined(separator: "\n      "))
    }

    private func openAsSheet() {
        let help = HelpState()
        help.topic = "Equations"
        var opened: SavedSheet?
        let view = HelpView(help: help, dark: false) { opened = $0 }
        show(NSHostingView(rootView: view), width: 920, height: 620)
        showFarAway()
        click(CGPoint(x: 920 - HelpView.margin - 50, y: 30))  // such a window has no toolbar
        check(
            "the button opens the examples as a sheet with the name of the topic",
            opened?.name == "Equations" && opened?.lines.first?.text == "x^2-4x+3=0",
            "\(String(describing: opened?.name))")
        window.orderOut(nil)
    }

    private func searchInHelp(_ help: HelpState) {
        func found(_ words: String) -> [String] {
            help.search = words
            return help.found.flatMap { topic in
                help.examples(of: topic).map { topic.examples[$0].typed }
                    + help.groups(of: topic).flatMap { $0.keys.map(\.keys) }
            }
        }
        check("the search finds a function by what it does", found("quartile").count >= 2)
        check("and by how it is typed", found("boxplot").contains("boxplot(L)"))
        check(
            "each word counts, in any order", found("deviation standard").contains("stdev(L)"),
            "\(found("deviation standard"))")
        check("nothing is found for what is not there", found("qwxz").isEmpty)
        help.search = " "
        check("without words, all topics are there", help.found.count == HelpTopic.all.count)
    }
}

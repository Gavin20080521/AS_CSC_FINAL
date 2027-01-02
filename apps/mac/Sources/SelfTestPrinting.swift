// The checks of the pages that Calc prints (docs/07-mac-app.md, section 3, step 24). macOS writes
// them into a file here; nothing goes to a printer.
import AppKit
import PDFKit

private let letter = CGSize(width: 612, height: 792)

extension SelfTestRun {
    private func pages(_ paper: CGSize = letter) -> PrintedSheet {
        PrintedSheet(model, paper: paper)
    }
    private func pdf(_ paper: CGSize = letter) -> PDFDocument? {
        PDFDocument(data: pages(paper).pdf())
    }

    /// As File → Print… does it, without its panel
    private func printed(on paper: String, turned: Bool) -> PDFDocument? {
        let file = folder.appendingPathComponent("Printed.pdf")
        let info = NSPrintInfo()
        info.paperName = NSPrinter.PaperName(paper)
        info.orientation = turned ? .landscape : .portrait
        info.jobDisposition = .save
        info.dictionary()[NSPrintInfo.AttributeKey.jobSavingURL] = file
        let operation = model.printing(info)
        (operation.showsPrintPanel, operation.showsProgressPanel) = (false, false)
        defer { try? FileManager.default.removeItem(at: file) }
        return operation.run() ? (try? Data(contentsOf: file)).flatMap(PDFDocument.init) : nil
    }

    /// What is wrong with the pages of the sheet as it is, or nil.
    func troubleWithPages() -> String? {
        let all = pages()
        for (n, page) in all.pages.enumerated() {
            if page.isEmpty && all.pages.count > 1 { return "page \(n + 1) is empty" }
            var bottom: CGFloat = 0
            for (piece, at) in page {
                let frame = CGRect(origin: at, size: piece.size)
                if frame.minY < bottom { return "\(frame) on page \(n + 1) is over another piece" }
                if !(frame.maxX <= all.size.width + 0.01 && frame.maxY < all.size.height - 12) {
                    return "\(frame) does not fit on page \(n + 1)"
                }
                bottom = frame.maxY
            }
        }
        return PDFDocument(data: all.pdf())?.pageCount == all.pages.count ? nil : "no PDF"
    }

    /// Whether anything is drawn around the page, where a printer may not reach
    private func isMarginWhite(_ page: PDFPage?) -> Bool {
        guard let page else { return false }
        let size = page.bounds(for: .mediaBox).size
        let (width, height, margin) = (Int(size.width), Int(size.height), 50)
        var dots = [UInt8](repeating: 255, count: width * height)
        return dots.withUnsafeMutableBytes { bytes in
            guard
                let cg = CGContext(
                    data: bytes.baseAddress, width: width, height: height, bitsPerComponent: 8,
                    bytesPerRow: width, space: CGColorSpaceCreateDeviceGray(),
                    bitmapInfo: CGImageAlphaInfo.none.rawValue)
            else { return false }
            page.draw(with: .mediaBox, to: cg)
            return (0..<height).allSatisfy { y in
                (0..<width).allSatisfy { x in
                    let isInside =
                        (margin..<width - margin).contains(x)
                        && (margin..<height - margin).contains(y)
                    return isInside || bytes[y * width + x] > 250
                }
            }
        }
    }

    func printing() {
        open([""])
        check("an empty sheet has nothing to print", model.isBlank)
        aLab()
        aNumberInItsField()
        aLongTable()
        whatIsTooLarge()
        for topic in HelpTopic.all where !topic.examples.isEmpty {
            let isOpen = sheets.open(topic.saved)
            settle()
            let trouble = troubleWithPages()
            check("the examples of \(topic.title) fit on pages", isOpen && trouble == nil, trouble)
        }
    }

    private func aLab() {
        open([""])
        model.addTable()
        settle()
        paste("t (s)\td (m)\n0\t0\n0.5\t1.2\n1\t4.8\n1.5\t11.1\n2\t19.5\n2.5\t30.8\n3\t44")
        model.requestFocus(id(model.entries.count - 1), caret: .end)
        settle()
        type("d ~ a t^2 + b t + c")
        keys("⏎")
        type("v(t) = 2a t + b")
        keys("⏎")
        type("v(3)")
        showFarAway()
        model.setName(of: .y, "Distance (m)")
        model.rename("Lab 4")
        let text = pdf()?.string ?? ""
        let missing = [
            "Lab 4", "(s)", "(m)", "11.1", "30.8", "44", "4.89", "0.99996", "29.37857143",
            "Distance (m)",
        ].filter { !text.contains($0) }
        check(
            "a page has the name of the sheet, the table, the results and the graph",
            missing.isEmpty && pdf()?.pageCount == 1, "no \(missing) in \(text)")
        check(
            "in letters and lines, no dots: it is sharp in every size",
            pages().pdf().range(of: Data("/Subtype /Image".utf8)) == nil)
        let rows = pages().pages[0].map(\.piece)
        check(
            "a fit says what was typed, its formula and R²",
            rows.count == 1 + 8 + 3 + 2 + 1, "\(rows.count) rows")
        check("nothing is in the margins", isMarginWhite(pdf()?.page(at: 0)))
        check("everything has its place", troubleWithPages() == nil, troubleWithPages())

        for (name, paper, turned) in [
            ("US Letter", "na-letter", false), ("A4", "iso-a4", false),
            ("A4 on its side", "iso-a4", true),
        ] {
            let made = printed(on: paper, turned: turned)
            let size = made?.page(at: 0)?.bounds(for: .mediaBox).size ?? .zero
            let same = pdf(size)
            let isRight =
                size
                == (turned
                    ? CGSize(width: 842, height: 595)
                    : name == "A4"
                        ? CGSize(width: 595, height: 842) : letter)
            check(
                "macOS prints the same on \(name)",
                isRight && made?.string == same?.string && made?.pageCount == (turned ? 2 : 1),
                "\(size), \(made?.pageCount ?? 0) pages: \(made?.string ?? "nothing")")
            check("with white margins", isMarginWhite(made?.page(at: 0)))
        }
        check(
            "a saved print has the name of the sheet", model.printing().jobTitle == "Lab 4",
            model.printing().jobTitle)
        let name = Sheets.fileName("Lab 4: 1/2 a")
        check("as far as it can be the name of a file", name == "Lab 4 - 1-2 a", name)

        model.toggleHidden(Drawing(id: id(0), column: 1))
        for i in 1...2 { model.toggleHidden(Drawing(id: id(i), column: nil)) }
        settle()
        check(
            "without the graph if nothing is on it", pages().pages[0].count == rows.count - 1,
            "\(pages().pages[0].count) rows")
    }

    /// One can press ⌘P while a cell is being typed.
    private func aNumberInItsField() {
        open([""])
        model.addTable()
        settle()
        paste("t\tv\n0\t1\n1\t3")
        click(0, 0, 2)
        keys("2⇥678")
        let isOpen = grid(0)?.field?.stringValue == "678"
        let text = printed(on: "na-letter", turned: false)?.string ?? ""
        check(
            "a number that is still in its field is printed", isOpen && text.contains("678"), text)
    }

    private func aLongTable() {
        open([""])
        model.addTable()
        settle()
        paste("n\tsquare\n" + (1...120).map { "\($0)\t\($0 * $0)" }.joined(separator: "\n"))
        model.rename("Squares")
        settle()
        let pdf = pdf()
        let texts = (0..<(pdf?.pageCount ?? 0)).map { pdf?.page(at: $0)?.string ?? "" }
        let squares = texts.flatMap {
            $0.split(whereSeparator: \.isWhitespace).compactMap { Int($0) }
        }
        check(
            "a long table goes on with its headings on each page",
            texts.count > 3 && texts.prefix(3).allSatisfy { $0.contains("square") },
            "\(texts.count) pages")
        check(
            "no row is missing", (11...120).allSatisfy { n in squares.contains(n * n) },
            "\(squares.count) numbers")
        check(
            "and each page has its number",
            texts.enumerated().allSatisfy { n, text in
                text.contains("Squares") && text.contains("\(n + 1) / \(texts.count)")
            }, texts.last)
        check("each row is on one page", troubleWithPages() == nil, troubleWithPages())
    }

    private func whatIsTooLarge() {
        let numbers = (1...60).map { "\($0 * 7 % 101)" }.joined(separator: ", ")
        open(["L = [\(numbers)]", "mean([\(numbers)])", "2 + 3", ""])
        let rows = pages().pages[0].map(\.piece)
        check(
            "a line that is too long goes on below, in letters of the same size",
            rows.count > 4 && rows.allSatisfy { $0.size.height > 11 } && troubleWithPages() == nil,
            "\(rows.map(\.size))")
        let text = pdf()?.string ?? ""
        check("with its result", text.contains("2 + 3 = 5") || text.contains("= 5"), text)
        check("a sheet without a name and a graph has neither", !text.contains("/"), text)

        open(["sin(30)", ""])
        check("angles in radians are not mentioned", pdf()?.string?.contains("degrees") == false)
        model.setDegrees(true)
        settle()
        check(
            "angles in degrees are", pdf()?.string?.contains("Angles in degrees") == true,
            pdf()?.string)

        open(["f(x) = x^3 - x"] + (1...18).map { "f(\($0))" } + [""])
        let graph = pages().pages[0].last?.piece
        check(
            "the graph gets smaller if it fits under the lines then",
            pages().pages.count == 1 && (150..<288).contains(graph?.size.height ?? 0),
            "\(pages().pages.count) pages, \(graph?.size ?? .zero)")
        check("and is whole", troubleWithPages() == nil && isMarginWhite(pdf()?.page(at: 0)))

        open((1...27).map { "\($0)" } + ["x^4 - 5x^2 + 4 = 0", ""])
        let all = pages().pages
        check(
            "an equation is on one page with its solutions",
            all.count == 2 && all[0].count == 27 && all[1].count == 5 + 1, "\(all.map(\.count))")
    }
}

// What the window "What You Can Write" has (docs/07-mac-app.md, section 3, step 24). An example is a
// line as one types it on the keyboard. The formula and the result beside it are worked out when they
// are shown, so they are what Calc really gives. How the window looks is in HelpView.swift.
import Foundation

struct HelpTopic: Identifiable {
    /// A line of a sheet, or a table
    struct Example {
        var typed: String
        var words: String
        var table: TypedTable?

        init(_ typed: String, _ words: String) { (self.typed, self.words) = (typed, words) }

        init(_ table: TypedTable, _ words: String) {
            (typed, self.words, self.table) = ("", words, table)
        }
    }
    struct Key {
        var keys: String
        var words: String

        init(_ keys: String, _ words: String) { (self.keys, self.words) = (keys, words) }
    }
    struct Group {
        var title: String
        var keys: [Key]
    }

    let title: String
    var examples: [Example] = []  // together they are one sheet
    var groups: [Group] = []  // or these, for what is not typed into a line
    var id: String { title }

    /// The topic as a new sheet
    var saved: SavedSheet {
        SavedSheet(
            name: title,
            lines: examples.map { SavedLine(text: $0.typed, table: $0.table.map(SavedTable.init)) })
    }
}

// MARK: The topics

extension HelpTopic {
    static let shortcuts = "Keyboard Shortcuts"

    static let all: [HelpTopic] = [
        HelpTopic(
            title: "Calculating",
            examples: [
                Example("2+3*4", "The key * is times"),
                Example("1/3+1/6", "Fractions, and the same as a decimal"),
                Example("2^10", "A power. Space or → leaves the exponent"),
                Example("sqrt(18)", "Square root"),
                Example("root(32,5)", "Any other root. Cube root: cbrt(27)"),
                Example("|3-8|", "Absolute value"),
                Example("5!", "Factorial"),
                Example("nCr(10,3)", "Ways to choose 3 of 10. With their order: nPr(10,3)"),
                Example("sin(30°)", "Degrees: ⇧⌥8, or type deg and press Tab"),
                Example("ln(e^2)", "Natural logarithm. With base 10: log(1000)"),
                Example("radius=3.7", "A name for a number"),
                Example("pi radius^2", "A space between two names is times"),
                Example("/2", "Goes on with the result above, which is also called Ans"),
                Example("6.02*10^23", "Large and small numbers"),
            ]),
        HelpTopic(
            title: "Functions and Graphs",
            examples: [
                Example("f(x)=x^2-4x+3", "A function. Click its zeros and its vertex on the graph"),
                Example("f(5)", "Its value at 5"),
                Example("y=2sin(x)", "A curve without a name"),
                Example("a=2", "A number with a slider: drag it, or press ▶"),
                Example("g(x)=a x+1", "Moves with the slider"),
                Example("2x+y=5", "A line, in any form"),
                Example("(1,3)", "A point"),
                Example("(a,f(a))", "A point that moves along the curve"),
            ]),
        HelpTopic(
            title: "Equations",
            examples: [
                Example("x^2-4x+3=0", "All solutions. The graph has a line at each"),
                Example("x^2=5,x>0", "Only the solutions in a range"),
                Example("2x+y=5,x-y=1", "Two equations together"),
                Example("sin(x)=1/2", "All solutions: k is any whole number"),
                Example("sin(x)=1/2,0<=x<=2pi", "Only those from 0 to 2π. ≤ is <="),
                Example("e^x=10", "Any equation"),
                Example("12=5b", "Any letter that has no value yet"),
                Example("2^10=1024", "Without a letter: whether it is true"),
            ]),
        HelpTopic(
            title: "Calculus",
            examples: [
                Example("f(x)=x^3-3x", "The function of the lines below"),
                Example("f'(x)", "Its derivative. ⌘D adds it for the chosen line"),
                Example("f'(2)", "The slope at 2"),
                Example("f'(x)=0", "Where the curve is flat"),
                Example("f''(x)", "The second derivative"),
                Example("(x^2 sin(x))'", "The derivative of what is in parentheses"),
                Example("int(f(x),0,1)", "An integral. Or type int and press Tab to go through it"),
                Example("int(x^2,0,3)", "⌘I adds one for the chosen line"),
            ]),
        HelpTopic(
            title: "Tables and Fits",
            examples: [
                Example(
                    TypedTable(columns: [
                        TypedTable.Column(heading: "t (s)", cells: ["0", "1", "2", "3", "4"]),
                        TypedTable.Column(
                            heading: "v (m/s)", cells: ["0.3", "2.2", "4.3", "6.1", "8"]),
                    ]),
                    "⌘T adds a table. Or paste one from Excel, Numbers or a web page"),
                Example("v=u+a t", "A fit: u and a have no value yet, so the table gives them"),
                Example("v(6)", "What the fit gives for 6"),
                Example("mean(v)", "A column is a list: here is its mean"),
            ]),
        HelpTopic(
            title: "Statistics",
            examples: [
                Example("L=[3,5,8,13]", "A list. A column of a table is one too"),
                Example("mean(L)", "Mean, or average"),
                Example("median(L)", "Median"),
                Example("stdev(L)", "Standard deviation of a sample. Of a population: stdevp(L)"),
                Example("stats(L)", "All of these at once"),
                Example("histogram(L,5)", "Histogram, with bars that are 5 wide"),
                Example("boxplot(L)", "Box plot"),
                Example("2L+1", "The same for each number"),
                Example("sum([1...10]^2)", "The sum 1² + 2² + … + 10²"),
            ]),
        HelpTopic(
            title: "Random Variables",
            examples: [
                Example("X~N(100,15)", "Normal: mean 100, standard deviation 15"),
                Example("P(X<110)", "A probability. The graph has it as an area"),
                Example("P(90<X<110)", "Between two numbers"),
                Example("P(X<a)=0.9", "The number with 90 % below it"),
                Example("Y~B(10,0.3)", "Binomial: 10 tries, each with the chance 0.3"),
                Example("P(Y>=3)", "3 or more of them. ≥ is >="),
                Example("E(Y)", "Mean, or expected value. Standard deviation: stdev(Y)"),
                Example(
                    "normalcdf(90,110,100,15)",
                    "As on a TI-84. So are normalpdf, invNorm, binompdf, binomcdf, tcdf, chi2cdf and the others"
                ),
            ]),
        HelpTopic(
            title: "Complex Numbers",
            examples: [
                Example("(2+3i)(1-i)", "i² is −1. In gray, the same number with its angle"),
                Example("sqrt(-4)", "The root of a negative number"),
                Example("w=3+4i", "A name for one. The graph has it as a point"),
                Example("|w|", "Its distance from 0"),
                Example("arg(w)", "Its angle"),
                Example("conj(w)", "Its conjugate"),
                Example("z^2+2z+5=0", "With z, also the solutions that are not real"),
                Example("e^(i pi)", "Euler’s identity"),
            ]),
        HelpTopic(
            title: "Matrices",
            examples: [
                Example("A=[2,1;1,-1]", "A new row begins after ; (or click Matrix for a size)"),
                Example("det(A)", "Determinant"),
                Example("A^-1", "Inverse"),
                Example("A^-1[5,1]", "Solves 2x + y = 5 and x − y = 1"),
                Example("A^T", "Transposed: its rows are columns"),
                Example("rref([2,1,5;1,-1,1])", "Reduced row echelon form"),
                Example("dot([1,2,3],[4,5,6])", "Dot product"),
                Example("cross([1,2,3],[4,5,6])", "Cross product"),
            ]),
        HelpTopic(
            title: "All Functions",
            groups: KeypadKey.functions.map { section in
                Group(
                    title: section.title,
                    keys: section.keys.filter { !$0.typed.isEmpty }.map { Key($0.written, $0.help) }
                )
            }),
        HelpTopic(
            title: "Copying",
            groups: [
                Group(
                    title: "Into homework",
                    keys: [
                        Key("⌘C", "The result of the line with the cursor"),
                        Key(
                            "⧉ beside a line",
                            "More of it: the exact number, rounded, or the whole line as a picture, as an equation for Word, or as LaTeX"
                        ),
                        Key("⇧⌘C", "The graph, in the right size for a page"),
                        Key(
                            "⌘C in a table", "The chosen cells, for a table in Word or Google Docs"),
                        Key("⧉ beside a table", "All of it, also rounded"),
                    ]),
                Group(
                    title: "The whole sheet",
                    keys: [
                        Key("⌘P", "On paper: its lines with their results, tables and the graph"),
                        Key("Export as PDF…", "In the menu File: the same pages as a file"),
                    ]),
                Group(
                    title: "On the graph",
                    keys: [
                        Key("Click x or y", "Gives the axis another name, as t (s)"),
                        Key("Export Graph…", "In the menu File: a PDF or PNG file"),
                    ]),
            ]),
        HelpTopic(
            title: shortcuts,
            groups: [
                Group(
                    title: "Lines",
                    keys: [
                        Key("Return", "A new line"),
                        Key("↑ ↓", "To the line above or below, and through a fraction"),
                        Key("⌘↑ ⌘↓", "To the first or the last line"),
                        Key("Tab ⇧Tab", "To the next or the previous box of a formula or table"),
                        Key("⌥↑ ⌥↓", "Moves the slider of the line by one step"),
                        Key("⌘Z ⇧⌘Z", "Undo, and redo"),
                        Key("⌘C", "Copies the result, or what is selected"),
                    ]),
                Group(
                    title: "For the chosen line",
                    keys: [
                        Key("⌘D", "Derivative"), Key("⌘I", "Integral, or probability"),
                        Key("⌘T", "Table of a curve, or an empty one"),
                        Key("⇧⌘H", "Hides its curve, or shows it again"),
                    ]),
                Group(
                    title: "Graph",
                    keys: [
                        Key("⌘+ ⌘−", "Zooms in and out"), Key("⌘0", "Standard view"),
                        Key("⌥⌘0", "Zooms to fit all curves and points"),
                        Key("⇧⌘C", "Copies the graph"),
                    ]),
                Group(
                    title: "Window",
                    keys: [
                        Key("⌘N", "New sheet"), Key("⌘O", "List of all sheets"),
                        Key("⌘P", "Prints the sheet, or saves it as a PDF"),
                        Key("⌘K", "Keypad"),
                        Key("⌘?", "The menu Help. Its search finds every command and function"),
                        Key("⌘,", "Settings"),
                    ]),
                Group(
                    title: "Quick Calc",
                    keys: [
                        Key("⌃⌥C", "Opens the small window over any app, and closes it"),
                        Key("⌘C", "Copies the result and closes the window: paste it with ⌘V"),
                        Key("Esc", "Closes the window. Its lines stay for the next time"),
                    ]),
            ]),
    ]
}

/// What is chosen or looked for in the window
@MainActor
final class HelpState: ObservableObject {
    @Published var topic: String? = HelpTopic.all[0].title
    @Published var search = ""
    private var sheets: [String: Sheet] = [:]

    /// The lines of a topic with their results. They never change.
    func sheet(of topic: HelpTopic) -> Sheet {
        if let sheet = sheets[topic.title] { return sheet }
        let sheet = Sheet(
            TypedSheet(
                texts: topic.examples.map(\.typed),
                tables: topic.examples.enumerated().compactMap { i, example in
                    example.table.map { (line: i, source: TableSource($0)) }
                }))
        sheets[topic.title] = sheet
        return sheet
    }

    // MARK: Search

    var isSearching: Bool { !words.isEmpty }
    /// Each of them has to be there: "normal prob" finds the normal distribution.
    private var words: [Substring] { search.split(whereSeparator: \.isWhitespace) }

    private func has(_ texts: String...) -> Bool {
        words.allSatisfy { word in
            texts.contains {
                $0.range(of: word, options: [.caseInsensitive, .diacriticInsensitive]) != nil
            }
        }
    }

    /// The topics in which something is found; all of them while nothing is looked for
    var found: [HelpTopic] {
        HelpTopic.all.filter {
            !isSearching || !examples(of: $0).isEmpty || !groups(of: $0).isEmpty
        }
    }

    /// Which examples to show. All of a topic, if its title has the words.
    func examples(of topic: HelpTopic) -> [Int] {
        topic.examples.indices.filter {
            has(topic.title, topic.examples[$0].typed, topic.examples[$0].words)
        }
    }

    func groups(of topic: HelpTopic) -> [HelpTopic.Group] {
        topic.groups.compactMap { group in
            let keys = group.keys.filter { has(topic.title, group.title, $0.keys, $0.words) }
            return keys.isEmpty ? nil : HelpTopic.Group(title: group.title, keys: keys)
        }
    }
}

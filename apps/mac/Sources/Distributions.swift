// Random variables (docs/07-mac-app.md, section 3, step 23) as Swift values: how one is
// distributed, what a P( ) is about, and the distributions to choose from. All of it is calculated
// in C++ (libs/stats and libs/sheet). What the graph shows of it is in GraphDistributions.swift,
// what the user can do with it in DistributionModel.swift.
import CalcSheetC
import Foundation

/// How a random variable is distributed: N(100, 15) (CalcDistribution).
struct Distribution: Equatable {
    var kind: CalcDistributionKind
    var first: Double  // its numbers
    var second: Double

    init(_ found: CalcDistribution) {
        (kind, first, second) = (found.kind, found.first, found.second)
    }

    private var c: CalcDistribution { CalcDistribution(kind: kind, first: first, second: second) }

    /// It has only whole numbers, so the graph shows bars.
    var isDiscrete: Bool { calc_distribution_is_discrete(c) }

    /// The curve at x, or for a discrete one P(X = x), the height of a bar.
    func density(at x: Double) -> Double { calc_distribution_density(c, x) }

    /// The part of the plane that shows it: all but its tails, and y from 0.
    var view: Extent {
        let view = calc_distribution_view(c)
        let half = isDiscrete ? 0.5 : 0  // of a bar
        return Extent(
            x: view.from - half...max(view.from, view.to) + half, y: 0...max(0, view.top))
    }

    /// P( ) of an event, or if `outside` 1 - P( ).
    func probability(of event: Event, outside: Bool = false) -> Double {
        let range = CalcProbabilityRange(
            from: event.from, to: event.to, with_from: event.withFrom, with_to: event.withTo)
        return calc_distribution_probability(c, range, outside)
    }
}

/// What is between the parentheses of a P( ): 85 < X < 115, X ≤ 3 or X = 3.
struct Event: Equatable {
    var from = -Double.infinity
    var to = Double.infinity
    var withFrom = false  // ≤ and not <
    var withTo = false
    var exactly = false  // X = 3: both ends are the 3

    static func equal(_ x: Double) -> Event {
        Event(from: x, to: x, withFrom: true, withTo: true, exactly: true)
    }
    static func below(_ x: Double, orEqual: Bool = false) -> Event {
        Event(to: x, withTo: orEqual)
    }
    static func above(_ x: Double, orEqual: Bool = false) -> Event {
        Event(from: x, withFrom: orEqual)
    }

    func contains(_ x: Double) -> Bool {
        (withFrom ? from <= x : from < x) && (withTo ? x <= to : x < to)
    }

    /// "85 < X < 115"
    func text(_ name: String) -> String {
        let number = { (value: Double) in NumberText.short(value, digits: 10) }
        if exactly { return "\(name) = \(number(from))" }
        if from == -.infinity { return "\(name) \(withTo ? "≤" : "<") \(number(to))" }
        if to == .infinity { return "\(name) \(withFrom ? "≥" : ">") \(number(from))" }
        return "\(number(from)) \(withFrom ? "≤" : "<") \(name) \(withTo ? "≤" : "<") \(number(to))"
    }
}

/// A random variable that the graph shows.
struct RandomVariable: Equatable {
    var name: String  // "X"
    var distribution: Distribution

    /// "P(X < 110) = 0.7475074625", with the 10 digits that a line of the sheet has.
    func text(_ event: Event, outside: Bool = false) -> String {
        let value = distribution.probability(of: event, outside: outside)
        return "\(outside ? "1 − " : "")P(\(event.text(name))) = "
            + NumberText.short(value, digits: 10)
    }
}

/// A line that is just a P( ), as P(85 < X < 115), 1 - P(X = 0) or P(X < a) = 0.95
/// (CalcProbability): what the graph shades, and where its numbers are in the text, so that
/// dragging an edge of the shaded part changes them.
struct ProbabilityInfo: Equatable {
    var variable: RandomVariable
    var line: Int?  // X ~ N(100, 15); nil for a Z that is N(0, 1) without a line
    var event: Event
    var outside: Bool  // it is about what is not in `event`
    // Empty for a number that is not there, as in P(X < 3).
    var fromBytes: Range<Int>
    var toBytes: Range<Int>
    var fromDraggable: Bool
    var toDraggable: Bool

    var distribution: Distribution { variable.distribution }
    func contains(_ x: Double) -> Bool { event.contains(x) != outside }
    /// "P(85 < X < 115) = 0.6826894921", with the numbers that its letters stand for
    var text: String { variable.text(event, outside: outside) }

    init(_ found: CalcProbability) {
        variable = RandomVariable(
            name: String(cString: found.variable), distribution: Distribution(found.distribution))
        line = found.has_line ? found.line : nil
        let range = found.range
        event = Event(
            from: range.from, to: range.to, withFrom: range.with_from, withTo: range.with_to,
            exactly: found.exactly)
        outside = found.outside
        fromBytes = found.from_start..<max(found.from_start, found.from_end)
        toBytes = found.to_start..<max(found.to_start, found.to_end)
        (fromDraggable, toDraggable) = (found.from_draggable, found.to_draggable)
    }
}

/// One of the distributions to choose from (CalcDistributionName).
struct DistributionName {
    var kind: CalcDistributionKind
    var name: String  // as it is typed: "N", "chi2"
    var shown: String  // "N(μ, σ)", "χ²(ν)"
    var title: String  // "Normal"
    var about: String  // when to use it: "heights, errors"
    var formula: Formula  // X ~ N(μ, σ)
    var start: Distribution  // what a click adds: N(0, 1)

    static let all: [DistributionName] = {
        var count = 0
        guard let names = calc_distribution_names(&count) else { return [] }
        return (0..<count).map { i in
            let name = names[i]
            return DistributionName(
                kind: name.kind, name: String(cString: name.name),
                shown: String(cString: name.shown), title: String(cString: name.title),
                about: String(cString: name.about),
                formula: name.formula.map { Sheet.formula($0) } ?? Formula(kind: .row),
                start: Distribution(name.start))
        }
    }()
}

extension Sheet {
    /// What to type below X ~ N(100, 15) for a first probability: "P(85 < X < 115)"; nil for other
    /// lines (calc_sheet_probability_text).
    func probabilityText(_ line: Int) -> String? {
        let text = String(cString: calc_sheet_probability_text(pointer, line))
        return text.isEmpty ? nil : text
    }

    /// The two lines that choosing a distribution adds, "X ~ N(0, 1)" and "P(-1 < X < 1)", with a
    /// letter that means nothing yet (calc_sheet_random_texts).
    func randomTexts(_ kind: CalcDistributionKind) -> [String] {
        let texts = calc_sheet_random_texts(pointer, kind)
        return [String(cString: texts.variable), String(cString: texts.probability)]
    }
}

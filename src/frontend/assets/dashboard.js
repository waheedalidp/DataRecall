"use strict";

const content = document.querySelector("#content");
const workspace = document.querySelector("#workspace");
const login = document.querySelector("#login");
const note = document.querySelector("#notification");
let csrf = "";
let renderId = 0;
let liveReport = null;

function element(tag, text = "", className = "") {
    const node = document.createElement(tag);
    if (text !== "") node.textContent = text;
    if (className) node.className = className;
    return node;
}

function container(tag, className, ...children) {
    const node = element(tag, "", className);
    node.append(...children);
    return node;
}

function button(label, action, primary = false) {
    const node = element("button", label, primary ? "primary" : "");
    node.type = "button";
    node.addEventListener("click", action);
    return node;
}

function link(label, view) {
    const node = element("a", label, "button");
    node.href = "#" + view;
    return node;
}

function notice(text, error = false) {
    note.textContent = text;
    note.hidden = !text;
    note.classList.toggle("error", error);
}

async function api(path, payload) {
    const options = {cache: "no-store", credentials: "same-origin"};
    if (payload !== undefined) {
        options.method = "POST";
        options.headers = {"Content-Type": "application/json", "X-DataRecall-CSRF": csrf};
        options.body = JSON.stringify(payload);
    }
    const response = await fetch("/api/v1/" + path, options);
    const data = await response.json();
    if (!response.ok) {
        if (response.status === 401 && path !== "session") signedOut();
        throw new Error(data.error || "Request failed");
    }
    return data;
}

function signedOut() {
    ++renderId;
    csrf = "";
    liveReport = null;
    content.replaceChildren();
    workspace.hidden = true;
    login.hidden = false;
}

function signedIn(session) {
    csrf = session.csrf;
    login.hidden = true;
    workspace.hidden = false;
    render();
}

document.querySelector("#login-form").addEventListener("submit", async event => {
    event.preventDefault();
    const passcode = document.querySelector("#passcode");
    const error = document.querySelector("#login-error");
    error.textContent = "";
    try {
        const session = await api("session", {passcode: passcode.value.trim()});
        passcode.value = "";
        signedIn(session);
    } catch (failure) {
        error.textContent = failure.message;
    }
});
document.querySelector("#logout").addEventListener("click", async () => {
    try {
        await api("logout", {});
        signedOut();
    } catch (failure) {
        notice(failure.message, true);
    }
});

function date(value) {
    return value === null || value === undefined ? "Unavailable" : new Date(value).toLocaleString();
}
function nice(value) {
    return String(value || "UNKNOWN").toLowerCase().replaceAll("_", " ").replace(/^./, ch => ch.toUpperCase());
}
function badge(state) {
    const good = state === "VERIFIED_ABSENT";
    const bad = ["REMAINING", "CONFIRMED_REAPPEARANCE"].includes(state);
    const uncertain = ["UNKNOWN", "POSSIBLE_VISUAL_REAPPEARANCE", "INSUFFICIENT_EVIDENCE"].includes(state);
    return element("span", (good ? "✓ " : bad ? "! " : uncertain ? "? " : "· ") + nice(state),
        "status " + (good ? "good" : bad ? "bad" : uncertain ? "warn" : "neutral"));
}
function heading(title, description, action) {
    const header = container("header", "heading", container("div", "", element("h1", title), element("p", description)));
    if (action) header.append(action);
    return header;
}
function panel(title, ...children) {
    return container("section", "panel", element("h2", title), ...children);
}
function metric(label, value, color = "") {
    return container("div", "panel metric", element("span", label), element("strong", String(value), color));
}
function empty(text) {
    return element("p", text, "empty");
}
function table(columns, rows) {
    const head = element("tr");
    for (const label of columns) {
        const item = element("th", label);
        item.scope = "col";
        head.append(item);
    }
    const body = element("tbody");
    for (const cells of rows) {
        const row = element("tr");
        for (const cell of cells) {
            const item = element("td");
            item.append(cell);
            row.append(item);
        }
        body.append(row);
    }
    return container("div", "table-wrap", container("table", "", container("thead", "", head), body));
}
function evidenceTable(rows) {
    return rows.length ? table(["Scope", "State", "Last observed"], rows.map(row => [
        row.configuration, badge(row.state), date(row.completed_ms)
    ])) : empty("No observations have been recorded.");
}
function scopeDetails(row) {
    const details = container("details", "", container("summary", "", element("strong", row.configuration + " "), badge(row.state)));
    details.append(element("p", date(row.started_ms) + " – " + date(row.completed_ms), "evidence"));
    if (row.interrupted) details.append(element("p", "Scan interrupted.", "warn"));
    const items = [
        ["Known exact copies", row.exact.filter(item => item.known), item => item.path],
        ["Newly discovered exact copies", row.exact.filter(item => !item.known), item => item.path],
        ["Possible visual matches", row.visual, item => item.path + " · Hamming distance " + item.distance],
        ["Coverage gaps", row.gaps, item => (item.path ? item.path + " · " : "") + item.reason]
    ];
    for (const [title, entries, label] of items) {
        if (!entries.length) continue;
        details.append(element("h3", title), container("ul", "evidence", ...entries.map(item => element("li", label(item)))));
    }
    return details;
}
function reportBody(run) {
    const grid = container("div", "grid report-grid",
        metric("Verified-absent scopes", run.absent, "good"), metric("Remaining scopes", run.remaining, "bad"),
        metric("Unknown scopes", run.unknown, "warn"));
    return [
        container("div", "spec", badge(run.state), element("p", "Reference " + run.reference),
            element("p", run.policy === "visual" ? "Exact + visual policy" : "Exact-only policy")),
        element("p", "Observed " + date(run.started_ms) + " – " + date(run.completed_ms), "muted"),
        element("p", run.saved ? "Saved verification evidence" : "Live results", "muted"),
        grid,
        element("p", run.verified_scope_percent === null ? "No scope percentage is available." :
            run.verified_scope_percent.toFixed(1) + "% of scopes verified absent for this run and policy.", "muted section"),
        ...(run.persistence_error ? [element("p", run.persistence_error, "error")] : []),
        ...(run.interrupted ? [element("p", "This run was interrupted.", "warn")] : []),
        ...run.scopes.map(scopeDetails), element("p", run.limitations, "muted section")
    ];
}

async function overview() {
    const data = await api("summary");
    const latest = data.latest;
    const result = container("div", "",
        heading("Overview", "Review saved fingerprints, verification evidence and recent activity.", link("New verification", "verify")),
        container("div", "grid",
            metric("Registered references", data.reference_count),
            metric("Enrolled storage agents", data.agent_count), metric("Configured scopes", data.scope_count)));
    const run = latest
        ? panel("Latest saved local run",
            container("div", "spec", badge(latest.state), element("time", date(latest.completed_ms))),
            element("p", (latest.policy === "visual" ? "Exact + visual" : "Exact only") + " · Reference " + latest.reference, "muted section"),
            container("div", "grid", metric("Verified absent", latest.absent, "good"), metric("Remaining", latest.remaining, "bad"), metric("Unknown", latest.unknown, "warn")),
            element("p", latest.verified_scope_percent.toFixed(1) + "% of scopes verified absent for this run.", "muted section"),
            container("div", "actions", button("Open scoped report", () => openReport(latest))))
        : panel("Latest saved local run", empty("Run a verification to see scope results here."));
    const observed = [...data.activity, ...data.remote_activity];
    const ghosts = observed.reduce((count, row) => count + row.exact.filter(item => !item.known).length, 0);
    const visual = observed.reduce((count, row) => count + row.visual.length, 0);
    const events = observed.filter(row => row.event.type === "CONFIRMED_REAPPEARANCE").length;
    const recent = panel("Recent stored observations",
        element("p", "Counts below cover the displayed history window. A location can appear in multiple observations.", "muted"),
        container("div", "grid", metric("New exact observations", ghosts), metric("Visual candidates", visual, "warn"), metric("Confirmed reappearances", events, "bad")),
        evidenceTable(observed.sort((a, b) => b.completed_ms - a.completed_ms)));
    result.append(container("div", "section", run), recent);
    return result;
}

function field(label, node) {
    return container("label", "", document.createTextNode(label), node);
}
function select(values, label) {
    const node = element("select");
    node.setAttribute("aria-label", label);
    for (const [key, name] of values) {
        const option = element("option", name);
        option.value = key;
        node.append(option);
    }
    return node;
}
function input(type) {
    const node = element("input");
    node.type = type;
    return node;
}
function referenceSelect(records, label = "Saved reference") {
    return select(records.map(row => [row.id, row.name || row.id]), label);
}
async function references() {
    const [page, cfg] = await Promise.all([api("references"), api("scopes")]);
    const results = element("div");
    const filter = input("search");
    filter.placeholder = "Name, reference ID or fingerprint";
    const pages = element("div", "", "actions");
    let current = page;
    function show() {
        const search = filter.value.trim().toLowerCase();
        const records = current.items.filter(row => (row.name + row.id + row.sha256).toLowerCase().includes(search));
        results.replaceChildren(...(records.length ? records.map(row => {
            const details = container("details", "", element("summary", row.name || row.id));
            details.append(element("p", "Reference " + row.id, "muted"), element("code", row.sha256),
                element("p", "Captured " + date(row.captured_ms) + " · " + row.provenance, "muted section"),
                element("p", row.perceptual ? "Perceptual fingerprint " + row.perceptual + " · " + row.algorithm :
                    row.limitation || "No perceptual fingerprint was captured.", "muted"));
            return details;
        }) : [empty(search ? "No matching reference on this page." : "There are no registered references on this page.")]));
        const previous = button("Previous", () => move(Math.max(0, current.offset - 20)));
        const next = button("Next", () => move(current.offset + 20));
        previous.disabled = current.offset === 0;
        next.disabled = !current.more;
        pages.replaceChildren(previous, next);
    }
    async function move(offset) {
        try { current = await api("references?offset=" + offset); show(); }
        catch (error) { notice(error.message, true); }
    }
    filter.addEventListener("input", show);
    show();
    const chosen = select(cfg.inputs.map(row => [row.id, row.id + (row.kind === "record" ? " (saved record)" : " (file)")]), "Approved input");
    const name = input("text");
    name.maxLength = 256;
    const visual = input("checkbox");
    function mode() {
        const record = cfg.inputs.find(row => row.id === chosen.value)?.kind === "record";
        name.disabled = record;
        visual.disabled = record;
    }
    chosen.addEventListener("change", mode);
    mode();
    const register = button("Register or import", async () => {
        register.disabled = true;
        try {
            await api("references", {input: chosen.value, name: name.disabled ? "" : name.value, visual: !visual.disabled && visual.checked});
            await move(0);
            notice("Reference saved.");
        } catch (error) { notice(error.message, true); }
        finally { register.disabled = false; }
    }, true);
    const form = cfg.inputs.length ? [field("Approved input", chosen), field("Display name", name),
        container("label", "check", visual, document.createTextNode("Capture a perceptual fingerprint")), register] :
        [empty("Add approved file or .drr input IDs in the private dashboard configuration.")];
    return container("div", "", heading("References", "Register approved inputs and inspect saved fingerprints."),
        panel("Approved input", ...form),
        panel("Registered references", field("Filter this page", filter), results, pages));
}

function delayed() {
    return new Promise(resolve => window.setTimeout(resolve, 350));
}
async function followJob(id, update) {
    for (;;) {
        const job = await api("jobs?id=" + encodeURIComponent(id));
        update(job);
        if (!["queued", "running"].includes(job.status)) return job;
        await delayed();
    }
}
async function scanPage(ghost) {
    const [page, cfg] = await Promise.all([api("references"), api("scopes")]);
    const target = select([["local", "Local scopes"], ["remote", "Enrolled agent scopes"]], "Operation location");
    const ref = referenceSelect(page.items);
    const otherReference = input("text");
    otherReference.maxLength = 32;
    otherReference.placeholder = "Optional reference ID from another page";
    const policy = select([["exact", "Exact only"], ["visual", "Exact + visual"]], "Policy");
    const threshold = input("number");
    threshold.min = "0"; threshold.max = "64"; threshold.value = "8"; threshold.disabled = true;
    policy.addEventListener("change", () => { threshold.disabled = policy.value === "exact"; });
    const scopeFields = element("fieldset");
    const confirmation = input("checkbox");
    const output = element("div", "", "section");
    const state = element("p", "", "muted");
    state.setAttribute("role", "status");
    let current = "";
    const cancel = button("Cancel job", async () => {
        try { await api("cancel", {id: current}); state.textContent = "Cancellation requested"; }
        catch (error) { notice(error.message, true); }
    });
    cancel.disabled = true;
    const start = button(ghost ? "Find copies" : "Start verification", async () => {
        if (!confirmation.checked) { notice("Confirm the authorized scope selection.", true); return; }
        const scopes = Array.from(scopeFields.querySelectorAll("input:checked"), node => node.value);
        const referenceId = otherReference.value.trim() || ref.value;
        if (!referenceId || !scopes.length) { notice("Choose a saved reference and at least one approved scope.", true); return; }
        start.disabled = true;
        output.replaceChildren();
        notice("");
        try {
            const operation = ghost ? "ghost" : target.value === "remote" ? "remote" : "verify";
            const created = await api("jobs", {operation, reference: referenceId, scopes, policy: policy.value,
                threshold: policy.value === "visual" ? Number(threshold.value) : 0, confirmed: true});
            current = created.id;
            cancel.disabled = false;
            const result = await followJob(current, job => { state.textContent = "Job " + nice(job.status).toLowerCase(); });
            if (result.result) {
                if (ghost) {
                    output.append(panel(result.result.coverage_complete ? "Copy search complete" : "Copy search has coverage gaps",
                        element("p", "Observed " + date(result.result.started_ms) + " – " + date(result.result.completed_ms), "muted"),
                        ...result.result.scopes.map(scopeDetails)));
                } else {
                    output.append(panel("New verification results", ...reportBody(result.result),
                        container("div", "actions", button("Open scoped report", () => openReport(result.result)))));
                }
            }
            if (result.error) notice(result.error, true);
        } catch (error) {
            notice(error.message, true);
        } finally {
            start.disabled = false; cancel.disabled = true; confirmation.checked = false;
        }
    }, true);
    function scopes() {
        scopeFields.replaceChildren(element("legend", "Authorized scopes"));
        const choices = cfg.scopes.filter(row => row.kind === target.value);
        if (!choices.length) scopeFields.append(empty("No scopes are configured for this selection."));
        for (const row of choices) {
            const option = input("checkbox");
            option.value = row.id;
            scopeFields.append(container("label", "check", option, document.createTextNode(row.id)));
        }
        const unavailable = target.value === "remote" && !cfg.remote_verification;
        start.disabled = unavailable || !choices.length || !page.items.length;
        state.textContent = unavailable ? "Remote verification requires an enrolled coordinator and a supported overall HTTPS deadline." : "";
        confirmation.checked = false;
    }
    target.addEventListener("change", scopes);
    scopes();
    return container("div", "", heading(ghost ? "Ghost copies" : "Verification",
        ghost ? "Find exact and possible visual matches in authorized scopes." : "Check scoped absence under an explicit verification policy."),
        panel("Configure the check",
            ...(!page.items.length ? [empty("Register a reference before starting a check.")] : []),
            container("div", "controls", ...(!ghost ? [field("Location", target)] : []), field("Saved reference", ref),
                field("Policy", policy), field("Hamming distance threshold", threshold)),
            ...(page.more ? [field("Reference ID from another page", otherReference)] : []), scopeFields,
            container("label", "check", confirmation, document.createTextNode("I authorize this check of the selected scopes.")),
            container("div", "actions", start, cancel), state), output);
}

function historyDetails(row) {
    const event = row.event;
    const details = scopeDetails(row);
    details.firstChild.append(document.createTextNode(" "), badge(event.type));
    details.append(element("p", event.explanation, "muted"));
    if (event.absence) {
        details.append(element("p", "Earlier absence observation " + event.absence, "evidence"),
            element("p", "Later observation " + row.id, "evidence"),
            element("p", "Possible interval " + date(event.start) + " – " + date(event.end), "evidence"),
            element("p", event.gap ? "Intervening evidence gaps remain." : "No intervening gap was recorded.", "evidence"));
    }
    return details;
}
async function historyPage() {
    const references = await api("references");
    const source = select([["local", "Local"], ["remote", "Distributed"]], "History source");
    const filter = select([["", "All references"], ...references.items.map(row => [row.id, row.name || row.id])], "Filter reference");
    const only = input("checkbox");
    const output = element("div");
    const paging = element("div", "", "actions");
    async function change(offset) {
        try {
            const query = new URLSearchParams({source: source.value, offset});
            if (filter.value) query.set("reference", filter.value);
            const result = await api((only.checked ? "events?" : "history?") + query);
            output.replaceChildren(...(result.items.length ? result.items.map(historyDetails) : [empty("No stored observations match this page.")]));
            const previous = button("Previous", () => change(Math.max(0, offset - 20)));
            const next = button("Next", () => change(offset + 20));
            previous.disabled = offset === 0; next.disabled = !result.more;
            paging.replaceChildren(previous, next);
        } catch (error) { notice(error.message, true); }
    }
    for (const item of [source, filter, only]) item.addEventListener("change", () => change(0));
    await change(0);
    return container("div", "", heading("Resurrection", "Review recorded observations and comparable reappearance intervals."),
        panel("Observation timeline", container("div", "controls", field("Source", source), field("Reference", filter)),
            container("label", "check", only, document.createTextNode("Show confirmed and possible reappearances only")), output, paging));
}
async function agentsPage() {
    const cards = element("div");
    async function refresh() {
        const agents = await api("agents");
        cards.replaceChildren(...(agents.length ? agents.map(agent => panel(agent.id,
            element("p", "Connection · " + agent.health.status, "muted"),
            element("p", "Latest successful communication · " + date(agent.health.success_ms), "muted"),
            element("p", "Enrolled scopes · " + agent.scopes.join(", "), "muted"),
            evidenceTable(agent.evidence))) : [panel("Configured agents", empty("No storage agents are enrolled."))]));
        return agents.length;
    }
    const count = await refresh();
    const check = button("Check connections", async () => {
        check.disabled = true;
        try {
            const job = await api("jobs", {operation: "status", reference: "", scopes: [], policy: "exact", threshold: 0, confirmed: true});
            await followJob(job.id, item => notice("Agent health check " + nice(item.status).toLowerCase() + "."));
            await refresh();
        } catch (error) { notice(error.message, true); }
        finally { check.disabled = false; }
    }, true);
    check.disabled = !count;
    return container("div", "", heading("Storage agents", "Connection health and saved verification evidence are shown separately.", check), cards);
}

function svgItem(tag, attributes) {
    const node = document.createElementNS("http://www.w3.org/2000/svg", tag);
    for (const [name, value] of Object.entries(attributes)) node.setAttribute(name, String(value));
    return node;
}
async function lineagePage() {
    const source = select([["local", "Local"], ["remote", "Distributed"]], "Lineage source");
    const output = element("div");
    const inspect = element("pre", "Select a node to inspect its evidence.", "inspect muted");
    async function redraw() {
        const data = await api("lineage?source=" + source.value);
        inspect.textContent = "Select a node to inspect its evidence.";
        if (!data.nodes.length) { output.replaceChildren(empty("Save a verification run to visualize its observed relationships.")); return; }
        const group = ["reference", "scope", "observation", "reappearance", "exact", "visual"];
        const rows = [0, 0, 0, 0];
        const positions = new Map();
        for (const node of data.nodes) {
            const index = group.indexOf(node.type);
            const column = index < 2 ? index : index < 4 ? 2 : 3;
            positions.set(node.id, [12 + column * 197, 16 + rows[column]++ * 49]);
        }
        const diagram = svgItem("svg", {viewBox: "0 0 800 " + (Math.max(...rows) * 49 + 24),
            role: "group", "aria-label": "Observed evidence relationships"});
        for (const edge of data.edges) {
            const [x1, y1] = positions.get(edge.from), [x2, y2] = positions.get(edge.to);
            const line = svgItem("line", {x1: x1 + 84, y1: y1 + 16, x2: x2 + 84, y2: y2 + 16, class: "graph-edge"});
            const title = svgItem("title", {}); title.textContent = edge.relation; line.append(title);
            diagram.append(line);
        }
        for (const node of data.nodes) {
            const [x, y] = positions.get(node.id);
            const mark = svgItem("g", {class: "node " + node.type, tabindex: 0, role: "button", "aria-label": node.label});
            mark.append(svgItem("rect", {x, y, width: 172, height: 34, rx: 6}));
            const label = svgItem("text", {x: x + 9, y: y + 22});
            label.textContent = node.label.length > 23 ? node.label.slice(0, 22) + "…" : node.label;
            mark.append(label);
            const detail = () => { inspect.textContent = node.label + "\n" + JSON.stringify(node.detail, null, 2); };
            mark.addEventListener("click", detail);
            mark.addEventListener("keydown", event => { if (["Enter", " "].includes(event.key)) { event.preventDefault(); detail(); } });
            diagram.append(mark);
        }
        output.replaceChildren(container("div", "graph-frame", diagram),
            ...(data.truncated ? [element("p", "The graph is limited to the first 96 evidence nodes.", "muted")] : []));
    }
    source.addEventListener("change", () => redraw().catch(error => notice(error.message, true)));
    await redraw();
    return container("div", "", heading("Data lineage", "Relationships represent observed matches and checks. Lines carry no direction."),
        panel("Evidence graph", field("Source", source), output, inspect));
}
function openReport(run) {
    liveReport = run;
    if (location.hash === "#report") render();
    else location.hash = "report";
}
async function reportPage() {
    const options = await api("reports");
    const run = liveReport || (await api("summary")).latest;
    const useSaved = element("form", "", "controls noprint");
    const runId = input("text");
    runId.maxLength = 32;
    runId.pattern = "[0-9a-f]{32}";
    runId.required = true;
    const open = element("button", "Open saved run");
    open.type = "submit";
    useSaved.append(field("Saved run ID", runId), open);
    async function reopen(id) {
        try { openReport(await api("report?id=" + encodeURIComponent(id))); }
        catch (error) { notice(error.message, true); }
    }
    useSaved.addEventListener("submit", event => { event.preventDefault(); reopen(runId.value.trim()); });
    if (options.latest_remote) {
        useSaved.append(button("Latest distributed run", () => reopen(options.latest_remote)));
    }
    const output = container("div", "", heading("Reports", "A record of evidence from selected scopes, times and policy."),
        panel("Open saved report", useSaved));
    if (!run) {
        output.append(panel("Scoped verification report", empty("Run verification before generating a report.")));
        return output;
    }
    const actions = container("div", "actions noprint", button("Print or save PDF", () => {
        content.querySelectorAll("details").forEach(item => { item.open = true; });
        window.print();
    }, true));
    if (run.saved) {
        const download = element("a", "Export JSON", "button");
        download.href = "/api/v1/report?format=json&id=" + encodeURIComponent(run.id);
        actions.append(download);
    }
    output.append(panel("Scoped verification report", element("p", "Run " + run.id, "muted"), ...reportBody(run), actions));
    return output;
}
const pages = {overview, references, ghost: () => scanPage(true), verify: () => scanPage(false),
    history: historyPage, agents: agentsPage, lineage: lineagePage, report: reportPage};
async function render() {
    if (!csrf) return;
    const id = ++renderId;
    notice("");
    const name = location.hash.slice(1);
    const view = Object.hasOwn(pages, name) ? name : "overview";
    for (const item of document.querySelectorAll("nav a")) {
        if (item.dataset.view === view) item.setAttribute("aria-current", "page");
        else item.removeAttribute("aria-current");
    }
    content.replaceChildren(empty("Loading dashboard…"));
    try {
        const page = await pages[view]();
        if (id === renderId) content.replaceChildren(page);
    } catch (error) {
        if (id === renderId) content.replaceChildren(panel("Page unavailable", element("p", error.message, "error")));
    }
}
document.querySelector(".skip").addEventListener("click", event => {
    event.preventDefault();
    document.querySelector("#main").focus();
});
window.addEventListener("hashchange", render);
api("session").then(signedIn).catch(() => signedOut());

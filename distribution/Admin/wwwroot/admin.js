"use strict";

const confirmDialog = document.getElementById("confirm-action");
let pendingAction;
let approvedButton;

for (const toggle of document.querySelectorAll("[data-password-toggle]")) {
    const password = document.getElementById(toggle.dataset.passwordToggle);
    if (!password) continue;

    toggle.hidden = false;
    toggle.addEventListener("click", () => {
        const show = password.type === "password";
        password.type = show ? "text" : "password";
        toggle.textContent = show ? "隐藏" : "显示";
        toggle.setAttribute("aria-label", show ? "隐藏密码" : "显示密码");
    });
}

document.querySelector("[data-focus-on-load='true']")?.focus();
document.addEventListener("submit", (event) => {
    const form = event.target;
    const button = event.submitter;
    const message = button?.dataset.confirm;

    if (message && button !== approvedButton) {
        event.preventDefault();
        if (typeof confirmDialog?.showModal !== "function") {
            if (window.confirm(message)) submitConfirmed(form, button);
            return;
        }
        if (confirmDialog.open) return;

        pendingAction = { form, button };
        confirmDialog.returnValue = "cancel";
        document.getElementById("confirm-message").textContent = message;
        document.getElementById("confirm-submit").textContent = button.dataset.confirmLabel;
        confirmDialog.showModal();
        return;
    }

    if (!form.dataset.busyText) return;
    if (form.getAttribute("aria-busy") === "true") {
        event.preventDefault();
        return;
    }

    const label = form.querySelector("[data-button-label]");
    if (label) {
        label.dataset.readyLabel = label.textContent;
        label.textContent = form.dataset.busyText;
    }
    form.setAttribute("aria-busy", "true");
});

function submitConfirmed(form, button) {
    approvedButton = button;
    try {
        form.requestSubmit(button);
    } finally {
        approvedButton = undefined;
    }
}

confirmDialog?.addEventListener("close", () => {
    if (!pendingAction) return;
    const { form, button } = pendingAction;
    pendingAction = undefined;

    if (confirmDialog.returnValue === "continue") {
        submitConfirmed(form, button);
    } else {
        button.focus();
    }
});

document.addEventListener("click", (event) => {
    if (confirmDialog?.open) return;
    for (const menu of document.querySelectorAll("[data-action-menu][open]")) {
        if (!menu.contains(event.target)) menu.open = false;
    }
});

document.addEventListener("keydown", (event) => {
    if (event.key !== "Escape" || confirmDialog?.open) return;
    const menu = event.target.closest?.("[data-action-menu][open]");
    if (menu) {
        menu.open = false;
        menu.querySelector("summary").focus();
    }
});

window.addEventListener("pageshow", (event) => {
    if (!event.persisted) return;
    for (const form of document.querySelectorAll("form[aria-busy='true']")) {
        form.removeAttribute("aria-busy");
        const label = form.querySelector("[data-ready-label]");
        if (label) label.textContent = label.dataset.readyLabel;
    }
});

const USERS = [
    { username: "admin", password: "admin123" },
    { username: "Amadou", password: "123" },
    { username: "Oma", password: "Oma123" }
];

const usernameInput = document.getElementById("username");
const passwordInput = document.getElementById("password");
const errorMsg = document.getElementById("errorMsg");
const loginBtn = document.getElementById("loginBtn");

function handleLogin() {

    const username = usernameInput.value.trim();
    const password = passwordInput.value;

    errorMsg.classList.remove("show");
    usernameInput.classList.remove("error-field");
    passwordInput.classList.remove("error-field");

    if (!username || !password) {

        if (!username) {
            usernameInput.classList.add("error-field");
        }

        if (!password) {
            passwordInput.classList.add("error-field");
        }

        errorMsg.textContent = "Veuillez remplir tous les champs.";
        errorMsg.classList.add("show");
        return;
    }

    const utilisateurValide = USERS.some(
        user =>
            user.username === username &&
            user.password === password
    );

    if (utilisateurValide) {

        sessionStorage.setItem("nkf_user", username);

        window.location.href = "dashboard.html";

    } else {

        usernameInput.classList.add("error-field");
        passwordInput.classList.add("error-field");

        errorMsg.textContent =
            "Identifiants incorrects. Veuillez réessayer.";

        errorMsg.classList.add("show");
    }
}

loginBtn.addEventListener("click", handleLogin);

document.addEventListener("keydown", (e) => {
    if (e.key === "Enter") {
        handleLogin();
    }
});
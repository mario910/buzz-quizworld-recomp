"""Local sign-in and account creation for the desktop RPCN launcher."""

import queue
import threading
import tkinter as tk
from tkinter import messagebox


def run(api, game=None):
    root = tk.Tk()
    root.title("Buzz!  ·  RPCN")
    root.resizable(False, False)
    bg, panel, ink, muted = "#100e22", "#24203e", "#ffffff", "#c5c0db"
    accent = "#7831d1"
    root.configure(bg=bg, padx=26, pady=20)
    font = ("Segoe UI", 11)
    root.option_add("*Font", font)
    status = tk.StringVar()
    mode = "login"
    busy = False
    events = queue.SimpleQueue()
    playable = game and game.is_file() and (game.parent / "runtime/EBOOT.elf").is_file()

    def label(parent, text, **kw):
        return tk.Label(
            parent, text=text, bg=bg, fg=kw.pop("fg", ink), anchor="w", **kw
        )

    label(root, "BUZZ!    /    RPCN", font=("Segoe UI", 11, "bold"), fg="#c7a1ff").pack(
        fill="x"
    )
    heading = label(root, "", font=("Segoe UI", 21, "bold"))
    heading.pack(fill="x", pady=(5, 2))
    hint = label(root, "", fg=muted, wraplength=415, justify="left")
    hint.pack(fill="x", pady=(0, 12))
    fields = {}
    for key, title in (
        ("id", "RPCN ID"),
        ("email", "Email"),
        ("password", "RPCN password"),
        ("repeat", "Repeat password"),
        ("token", "Email token"),
    ):
        frame = tk.Frame(root, bg=bg)
        label(frame, title, fg=muted).pack(fill="x")
        entry = tk.Entry(
            frame,
            width=42,
            bg=panel,
            fg=ink,
            insertbackground=ink,
            relief="flat",
            show="" if key in ("id", "email") else "*",
            exportselection=False,
        )
        entry.pack(fill="x", ipady=7, pady=(3, 9))
        fields[key] = (frame, entry)

    feedback = label(
        root, "", textvariable=status, fg="#ead8ff", wraplength=415, justify="left"
    )
    actions = tk.Frame(root, bg=bg)
    buttons = []

    def button(text, command, primary=False):
        btn = tk.Button(
            actions,
            text=text,
            command=command,
            bg=accent if primary else panel,
            fg=ink,
            activebackground="#6032a4",
            activeforeground=ink,
            relief="flat",
            borderwidth=0,
            pady=8,
            cursor="hand2",
        )
        btn.pack(fill="x", pady=3)
        buttons.append(btn)

    # Only the Tk thread touches widgets. Each sign-in gets a fresh queue.
    commands = None
    rows = []
    friend_panel = tk.Frame(root, bg=bg)
    add_row = tk.Frame(friend_panel, bg=bg)
    add_row.pack(fill="x", pady=(0, 10))
    target = tk.Entry(add_row, bg=panel, fg=ink, insertbackground=ink,
                      relief="flat", exportselection=False)
    target.pack(side="left", fill="x", expand=True, ipady=7)
    roster = tk.Listbox(friend_panel, width=43, height=9, bg=panel, fg=ink,
                        selectbackground=accent, selectforeground=ink, activestyle="none",
                        relief="flat", exportselection=False)
    scroll = tk.Scrollbar(friend_panel, command=roster.yview)
    roster.configure(yscrollcommand=scroll.set)
    scroll.pack(side="right", fill="y")
    roster.pack(fill="both", expand=True)
    pending = False

    def send(action):
        nonlocal pending
        if pending or commands is None:
            return
        peer = ""
        if action == "add":
            peer = target.get().strip()
            try:
                api.validate_name(peer)
            except api.ProtocolError as exc:
                status.set(str(exc))
                return
        elif action not in ("logout", "play"):
            if not roster.curselection():
                return
            peer = rows[roster.curselection()[0]][0]
        if peer:
            question = {
                "remove": f"Remove {peer} from your RPCN friends?",
                "decline": f"Decline the request from {peer}?",
                "cancel": f"Cancel your request to {peer}?",
                "accept": f"Add {peer} to your RPCN friends?",
                "add": f"Send a friend request to {peer}?",
            }[action]
            if not messagebox.askyesno("RPCN", question, parent=root, default="no"):
                return
        if mode != "friends" or commands is None:
            return
        pending = True
        status.set("Connecting…" if action == "play" else "Please wait…")
        friend_buttons()
        commands.put((action, peer))

    add_btn = tk.Button(add_row, text="Send request", command=lambda: send("add"),
                        bg=accent, fg=ink, relief="flat", pady=6, cursor="hand2")
    add_btn.pack(side="right", padx=(8, 0))

    def friend_buttons(*_):
        for btn in buttons:
            btn.destroy()
        buttons.clear()
        if roster.curselection():
            kind = rows[roster.curselection()[0]][1]
            if kind == "incoming":
                button("Accept request", lambda: send("accept"), True)
                button("Decline request", lambda: send("decline"))
            elif kind == "sent":
                button("Cancel request", lambda: send("cancel"))
            else:
                button("Remove friend", lambda: send("remove"))
        if playable:
            button("Play Quiz World", lambda: send("play"), True)
        button("Sign out", lambda: send("logout"))
        for btn in [add_btn, target, *buttons]:
            btn.configure(state="disabled" if pending else "normal")

    roster.bind("<<ListboxSelect>>", friend_buttons)

    def show_friends(snapshot):
        nonlocal rows
        if mode != "friends":
            switch("friends")
            target.configure(state="normal")
            target.delete(0, tk.END)
            target.focus_set()
            roster.selection_clear(0, tk.END)
        selected = rows[roster.curselection()[0]][:2] if roster.curselection() else None
        rows = snapshot
        roster.delete(0, tk.END)
        for i, (peer, kind, state) in enumerate(rows):
            caption = {"incoming": "Request received", "sent": "Request sent"}.get(
                kind, {0: "Offline", 1: "Quiz World", 9: "Online"}[state])
            roster.insert(tk.END, f"  {peer}    ·    {caption}")
            if selected == (peer, kind):
                roster.selection_set(i)
                roster.see(i)
        hint.configure(text="Enter an RPCN ID or select a player below." if rows
                       else "No friends yet. Enter an RPCN ID to send a request.")
        friend_buttons()

    def switch(target, message=""):
        nonlocal mode
        mode = target
        status.set(message)
        for key, (frame, entry) in fields.items():
            frame.pack_forget()
            if key != "id":
                entry.delete(0, tk.END)
        feedback.pack_forget()
        actions.pack_forget()
        for btn in buttons:
            btn.destroy()
        buttons.clear()
        friend_panel.pack_forget()
        if mode == "friends":
            heading.configure(text="Friends · " + fields["id"][1].get().strip())
            friend_panel.pack(fill="x")
            feedback.pack(fill="x", pady=4)
            actions.pack(fill="x")
            return
        signup = mode == "create"
        heading.configure(text="Create account" if signup else "Sign in")
        hint.configure(
            text=(
                "Choose a public player name and an email you can access. RPCN will send a token there."
                if signup
                else "Use a dedicated RPCN account. Never enter your PlayStation password."
            )
        )
        for key in (
            ("id", "email", "password", "repeat")
            if signup
            else ("id", "password", "token")
        ):
            fields[key][0].pack(fill="x")
        feedback.pack(fill="x", pady=4)
        actions.pack(fill="x")
        if signup:
            button("Create RPCN account", lambda: submit("create"), True)
            button("Back to sign in", lambda: switch("login"))
        else:
            if playable:
                button("Sign in and play", lambda: submit("play"), True)
            button("Manage friends", lambda: submit("friends"))
            button(
                "Verify login without starting the game",
                lambda: submit("verify"),
                not playable,
            )
            button("Resend email token", lambda: submit("resend"))
            button("Create a new account", lambda: switch("create"))
        fields["password" if fields["id"][1].get() else "id"][1].focus_set()

    def worker(action, name, password, email, token):
        try:
            with api.connect() as tls:
                api.hello(tls)
                if action == "create":
                    api.create_account(tls, name, password, email)
                elif action == "resend":
                    api.resend_token(tls, name, password)
                else:
                    api.login(tls, name, password, token)
                    del password, token
                    if action == "friends":
                        action = api.friend_session(tls, name, commands, events)
                    if action == "play":
                        events.put(
                            (
                                "playing",
                                "Connected to RPCN. Keep this window open while playing.",
                            )
                        )
                        if api.serve(tls, game, name):
                            raise api.ProtocolError(
                                "The game stopped with an error. Check the game log."
                            )
            events.put((action, name))
        except (api.ProtocolError, OSError, EOFError) as error:
            events.put(("error", str(error)))
        except Exception:  # noqa: BLE001 - restore the window without printing sensitive input
            events.put(("error", "Unexpected launcher error. No automatic retry."))

    def submit(action):
        nonlocal busy, commands, pending
        if busy:
            return
        name, email, password, repeat, token = (
            entry.get() for _, entry in fields.values()
        )
        name, email, token = name.strip(), email.strip(), token.strip()
        try:
            api.validate_account(name, password)
            if action == "create":
                api.validate_email(email)
                if password != repeat:
                    raise api.ProtocolError("Passwords do not match.")
                if not messagebox.askyesno(
                    "Create account",
                    f"Register {name} on {api.HOST} with {email}?\n\nSave your password privately. This launcher will not store it.",
                    default="no",
                    parent=root,
                ):
                    return
            if action == "resend" and not messagebox.askyesno(
                "Resend token",
                f"Request another token email for {name}?",
                default="no",
                parent=root,
            ):
                return
        except api.ProtocolError as exc:
            status.set(str(exc))
            return
        busy = True
        pending = False
        commands = queue.Queue()
        status.set("Connecting to RPCN…")
        for key, (_, entry) in fields.items():
            if key not in ("id", "email"):
                entry.delete(0, tk.END)
            entry.configure(state="disabled")
        for btn in buttons:
            btn.configure(state="disabled")
        threading.Thread(
            target=worker,
            args=(action, name, password, email, token),
            daemon=True,
        ).start()

    def poll():
        nonlocal busy, commands, pending
        while not events.empty():
            result, value = events.get()
            if result == "friends":
                show_friends(value)
                continue
            if result in ("changed", "sent"):
                pending = False
                status.set(value)
                if result == "sent":
                    target.configure(state="normal")
                    target.delete(0, tk.END)
                friend_buttons()
                continue
            if result == "playing":
                if mode == "friends":
                    friend_panel.pack_forget()
                    actions.pack_forget()
                    heading.configure(text="Quiz World")
                    hint.configure(text="Return here after closing the game.")
                status.set(value)
                continue
            busy = False
            for _, entry in fields.values():
                entry.configure(state="normal")
            for btn in buttons:
                btn.configure(state="normal")
            commands = None
            if mode == "friends":
                switch("login", value if result == "error" else
                       "Signed out." if result == "logout" else "Game closed. Signed out.")
            elif result == "error":
                status.set(value)
            elif result == "create":
                switch(
                    "login",
                    f"Account {value} created. Check your email and enter the token and password to verify.",
                )
            elif result == "resend":
                status.set("Token requested. Check your inbox and spam folder.")
            elif result == "verify":
                status.set(f"Login verified for {value}. You are now signed out.")
            else:
                status.set("Game closed. Signed out.")
        root.after(100, poll)

    def close():
        if not busy or messagebox.askyesno(
            "Disconnect",
            "Sign out and close the connection? This will disconnect a running game."
            if mode == "friends" else
            "Close the connection? A submitted registration may still complete.",
            default="no",
            parent=root,
        ):
            root.destroy()

    root.protocol("WM_DELETE_WINDOW", close)
    switch(mode)
    poll()
    root.mainloop()
    return 0

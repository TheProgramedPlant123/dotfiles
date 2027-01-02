# ─── Meta ───────────────────────────────────────────────────────
# Created by Phunt_Vieg_
# Ensure running interactively
[[ $- != *i* ]] && return

# ─── History ─────────────────────────────────────────────────────
HISTSIZE=5000
HISTFILE=~/.zsh_history
SAVEHIST=$HISTSIZE
setopt hist_ignore_all_dups hist_save_no_dups extended_history
setopt appendhistory
setopt sharehistory

# ─── Keybinds ────────────────────────────────────────────────────
bindkey -e

# ─── FZF ─────────────────────────────────────────────────────────
eval "$(fzf --zsh)"
# FZF theme catppuccin
export FZF_DEFAULT_OPTS=" \
--color=bg+:#313244,bg:#1E1E2E,spinner:#F5E0DC,hl:#F38BA8 \
--color=fg:#CDD6F4,header:#F38BA8,info:#CBA6F7,pointer:#F5E0DC \
--color=marker:#B4BEFE,fg+:#CDD6F4,prompt:#CBA6F7,hl+:#F38BA8 \
--color=selected-bg:#45475A \
--color=border:#313244,label:#CDD6F4"
export FZF_TAB_COLORS='fg:#CDD6F4,bg:#1E1E2E,hl:#F38BA8,min-height=5'

# ─── Zinit ───────────────────────────────────────────────────────
# Set the directory we want to store zinit and plugins
ZINIT_HOME="${ZDG_DATA_HOME:-${HOME}/.local/share}/zinit/zinit.git"
# Download Zinit, if it's not there yet
if [ ! -d "$ZINIT_HOME" ]; then
    mkdir -p "$(dirname $ZINIT_HOME)"
    git clone https://github.com/zdharma-continuum/zinit.git "$ZINIT_HOME"
fi
# zinit takes longer to start than all the plugins together, so it only starts
# when you call it (zinit update, ...)
zinit() { unfunction zinit; source "${ZINIT_HOME}/zinit.zsh"; zinit "$@" }
alias zi=zinit

# Add in zsh plugins, straight from zinit's folder (zinit downloads a missing one)
_plugin() {
    local file=${ZINIT_HOME:h}/plugins/${1/\//---}/${1:t}.plugin.zsh
    if [[ -f $file ]]; then source $file; else zinit light $1; fi
}
_plugin zsh-users/zsh-syntax-highlighting
_plugin zsh-users/zsh-completions
_plugin zsh-users/zsh-autosuggestions
_plugin Aloxaf/fzf-tab
fpath=(${ZINIT_HOME:h}/completions $fpath)

# ─── Completion ──────────────────────────────────────────────────
# The full check is slow, so only do it when a completion folder has changed
autoload -Uz compinit
_dump=~/.zcompdump
_new=($^fpath(N/e:'[[ $REPLY -nt $_dump ]]':))
if [[ -s $_dump && $#_new -eq 0 ]]; then
    compinit -C
else
    compinit && touch $_dump
fi
unset _dump _new

# Completion styling
zstyle ':completion:*' matcher-list 'm:{A-Za-z}={A-Za-z}'
zstyle ':completion:*' list-colors "${(s.:.)LS_COLORS}"
zstyle ':completion:*' menu no
zstyle ':fzf-tab:*' use-fzf-default-opts yes
zstyle ':fzf-tab:*' fzf-flags --height=17
zstyle ':fzf-tab:complete:*' fzf-preview '
if [ -d "$realpath" ]; then
    eza --icons --tree --level=2 --color=always "$realpath"
elif [ -f "$realpath" ]; then
    bat -n --color=always --line-range :500 "$realpath"
fi
'

# Prepare the gray suggestions once per terminal, not again at every prompt
ZSH_AUTOSUGGEST_MANUAL_REBIND=1

# ─── Aliases ─────────────────────────────────────────────────────
alias ls='eza --icons --color=auto'
alias ll='eza --icons --color=auto -l'
alias la='eza --icons --color=auto -a'
alias lla='eza --icons --color=auto -la'
alias lt='eza --icons --color=auto -a --tree --level=1'
alias grep='grep --color=auto'
alias vim='nvim'

# ─── Python Venv Functions ─────────────────────────────────────────
_activate_venv() { 
    if [[ -f "$1/bin/activate" ]]; then
        source "$1/bin/activate"
    else
        echo "Error: Virtual environment not found at '$1'."
    fi
}

mkvenv() {
    local name="${1:-.venv}"
    if [[ ! -d "$name" ]]; then
        python3 -m venv "$name" || return 1
    fi

    _activate_venv "$name"
}

venv() { _activate_venv "${1:-.venv}" }

# ─── Tools Init ──────────────────────────────────────────────────
# Setup bat (better than cat)
export BAT_THEME="base16"
alias bat='bat --paging=never'

# Setup zoxide (better than cd)
eval "$(zoxide init zsh)"

# Allowing comments in interactive zsh commands
setopt interactivecomments


# Pokemon startup
_fetch() { _fetch_size="$COLUMNS $LINES"; ~/.config/fastfetch/fit.sh "$HOME/.config/fastfetch/config.jsonc" $COLUMNS $LINES }
clear && _fetch
# redraw it when the window is resized, until you run your first command
_fetch_done() { _fetch_over=1 }
autoload -Uz add-zsh-hook && add-zsh-hook preexec _fetch_done
TRAPWINCH() {
    # only at the prompt: in the middle of the start-up it breaks the prompt below
    [[ -z $_fetch_over ]] && zle || return 0
    clear; _fetch
    zle reset-prompt
    return 0
}

# Initialize Oh-My-Posh
eval "$(oh-my-posh init zsh --config ~/.config/ohmyposh/arch-gray.omp.json)"
# if the window was resized during the start-up, draw it again once before the first prompt
_fetch_fit() {
    add-zsh-hook -d precmd _fetch_fit
    [[ $_fetch_size == "$COLUMNS $LINES" ]] || { clear; _fetch }
}
add-zsh-hook precmd _fetch_fit


typeset -U path   # no doubles
path=(~/.local/bin ~/.npm-global/bin $path ~/.spicetify)

<div align="center">

# 🛡️ Cardputer Tools

**Canivete suíço de rede — defensivo — para o M5Stack Cardputer**

Um conjunto de ferramentas de segurança de rede que apenas **escutam, detectam e auditam**,
reunidas num menu em carrossel com visual estilo HUD. Feito em C++ / PlatformIO.

![plataforma](https://img.shields.io/badge/plataforma-M5Stack%20Cardputer-blue)
![esp32](https://img.shields.io/badge/chip-ESP32--S3-informational)
![licença](https://img.shields.io/badge/licença-MIT-green)

<br>

<img src="docs/menu.jpg" width="440" alt="Menu Cardputer Tools rodando na tela externa do ADV">

</div>

---

> ⚠️ **Uso responsável.** Todas as ferramentas apenas **escutam** o ar, analisam a **sua
> própria** rede ou conversam entre aparelhos do próprio dono. Nenhuma envia ataques, derruba
> dispositivos ou interfere em rede nenhuma. Use somente na sua própria rede ou com autorização
> do responsável. No Brasil, acessar ou atrapalhar redes e dispositivos de terceiros sem
> autorização é crime (Lei 12.737/2012) — e radioamadores respondem também perante a Anatel.

---

## ✨ Destaques

- **Foco defensivo / blue-team** — detecta ataques e mapeia a própria rede, sem nunca atacar.
- **19 ferramentas** num menu/desktop com **molduras octógono neon** e fundo HUD.
- **Assistente de IA na nuvem** (Groq) com persona de segurança de redes defensiva.
- **Histórico de eventos (Logs)** salvo na memória do aparelho (NVM), com data e hora.
- **Desligamento por software** — desliga/reinicia pelo menu; no ADV a tela externa mostra uma arte **BLUE TEAM** enquanto o aparelho dorme (em vez de ficar branca).
- **Atualização OTA pela WiFi** (pelo navegador) — sem cabo e sem botão.
- **Chat direto entre dois Cardputers** via ESP-NOW, sem internet.
- **Sentinelas coordenados** — dois cards na mesma rede se avisam por ESP-NOW quando um detecta algo (faixa roxa no card parceiro).
- **Painel Web (PWA)** — controle pelo navegador do celular, com atalho na tela inicial e nome `.local`.
- **Detector de Áudio** — mede o som pelo microfone embutido (VU + gráfico) e avisa em estouros; com **dois cards**, eles comparam por ESP-NOW qual ouviu mais forte e apontam **de que lado veio o som**.
- **Localizador de Sinal** — varre os dispositivos **WiFi e Bluetooth** em volta e, ao escolher um alvo, vira um "medidor de temperatura" pela força do sinal (RSSI) com **bip estilo contador Geiger** que acelera ao se aproximar — ajuda a **achar fisicamente** câmeras, bugs, AirTags ou roteadores escondidos.
- **Verificador de Blindagem e Vigia de Alvos** — mede a resistência das redes a deauth e observa alvos escolhidos.
- **Descanso de tela** com relógio de ponteiros + abertura animada.
- Roda no **Cardputer v1.1** e no **Cardputer ADV** (com a tela externa 320×240 do kit).

## 🧰 Ferramentas

| # | Ferramenta | O que faz |
|---|------------|-----------|
| 📡 | **Radar WiFi** | Lista as redes ao redor com sinal, canal e aponta o melhor canal. |
| 🛡️ | **Detector de Deauth** | Em modo promíscuo, avisa quando há ataques de desautenticação por perto. |
| 👥 | **Detector Evil Twin** | Identifica pontos de acesso falsos (redes "gêmeas" tentando se passar pela real). |
| 🔵 | **Anti-Tracker BLE** | Varre o Bluetooth atrás de rastreadores (AirTag, Tile, SmartTag) próximos. |
| 🏠 | **Sentinela da Rede** | Monitora quem está na sua rede (via ARP) e alerta quando um aparelho **entra** (novo), **sai** ou **volta**. Com dois cards na mesma rede, um avisa o outro por ESP-NOW (**coordenação**). |
| 💬 | **Chat ESP-NOW** | Conversa direta entre dois Cardputers, sem WiFi nem internet. |
| 🔍 | **Scanner de Rede** | Descobre os aparelhos da rede, escaneia portas, identifica serviço, fabricante (OUI) e tipo do dispositivo. |
| 🌐 | **DNS Resolver** | Resolve domínio → IP e o reverso (IP → nome, via PTR). |
| 🖥️ | **Terminal** | Três abas numa só: **Shell** de comandos, **Serial (UART)** pelo Grove, e cliente **Telnet** pela WiFi. |
| 📱 | **QR Code** | Gera QR Code na tela a partir de texto/URL, com atalhos para rede WiFi e para o repositório. |
| 🤖 | **Assistente IA** | Pergunta a uma IA na nuvem (Groq) sobre segurança de redes defensiva — resposta direto na tela. Precisa de uma chave de API grátis. |
| 🗂️ | **Logs** | Histórico de eventos de segurança (deauth, evil twin, aparelho novo/saiu/voltou, alvo visto, coordenação), salvo na memória com data/hora. |
| 📲 | **Painel Web** | Controle o Cardputer pelo navegador do celular/PC na mesma WiFi — status, comandos, chat e logs. Instala como atalho (PWA) e tem nome `.local` (mDNS). |
| 🎯 | **Vigia de Alvos** | Lista de observação: marque redes/BSSIDs e seja avisado quando um "alvo" aparecer no ar. |
| 🔒 | **Verificador de Blindagem** | Classifica as redes ao redor pela resistência a deauth (WPA3 = blindada, WPA2 = vulnerável, aberta = fraca) e aponta a sua. |
| 🎙️ | **Detector de Áudio** | Mede o nível do som pelo microfone embutido (barra VU, pico e gráfico), bipa e registra os estouros no Log. Com **dois cards**, eles trocam por ESP-NOW a intensidade ouvida e apontam qual está **mais perto** da origem do som. |
| 📶 | **Localizador de Sinal** | Varre os dispositivos **WiFi e Bluetooth** (em duas fases, pois os rádios não ligam juntos) e os ordena por força de sinal — WiFi com fabricante pelo OUI, BLE com nome/MAC. Ao escolher um alvo, usa o rádio certo (WiFi em modo promíscuo travado no canal, ou scan BLE contínuo) e mostra um medidor de "temperatura" (FRIO → MUITO QUENTE) com **bip estilo Geiger** que acelera ao se aproximar — para **achar fisicamente** câmeras, bugs, AirTags ou roteadores escondidos. |
| ⬇️ | **Atualizar (OTA)** | Grava uma firmware nova pela WiFi, pelo navegador. |
| 🔌 | **Desligar** | Desliga o aparelho por software (desligamento real ou sono profundo). |

## 🖥️ Hardware

- **M5Stack Cardputer** (StampS3 / ESP32-S3, teclado de 56 teclas, tela 240×135).
- Opcional: **kit de tela externa do Cardputer ADV** (ST7789 320×240) — o sistema roda espelhado
  nas duas telas no alvo `cardputer_adv`.

## 🚀 Compilar e gravar

Projeto em **PlatformIO** (VS Code). Dois alvos:

| Alvo | Aparelho |
|------|----------|
| `cardputer` | Cardputer v1.1 (só a tela nativa) |
| `cardputer_adv` | Cardputer ADV (com a tela externa do kit) |

Bibliotecas (o PlatformIO baixa sozinho): `M5Cardputer`, `NimBLE-Arduino`, `QRCode`, `ArduinoJson`.
Partição: `default_8MB.csv` (com espaço de OTA).

```bash
# compilar e gravar pelo cabo (primeira vez)
pio run -e cardputer -t upload          # v1.1
pio run -e cardputer_adv -t upload      # ADV
```

## 📶 Atualização OTA (sem cabo)

Depois da primeira gravação pelo cabo, as próximas vão pela WiFi:

1. Compile (**Build**) o firmware no PlatformIO.
2. No Cardputer, abra **Atualizar (OTA)** → ele conecta no WiFi e mostra `http://<IP>` e o modelo.
3. No navegador (PC ou celular, mesma rede), abra o endereço, envie o **`firmware.bin`** da pasta
   certa (`.pio/build/cardputer/` para o v1.1, `.pio/build/cardputer_adv/` para o ADV) e clique em
   **Atualizar**. O aparelho grava e reinicia sozinho.

> A rede do Scanner/Sentinela/DNS/OTA é a salva no **Sentinela da Rede** — configure-a lá uma vez.

## 🤖 Configurar o Assistente IA

A ferramenta de IA usa a **API do Groq** (tem camada grátis). A chave fica num arquivo
`src/secrets.h` que **não** vai para o GitHub (está no `.gitignore`).

1. Crie uma conta em **[console.groq.com](https://console.groq.com)** (dá para entrar com Google).
2. Vá em **API Keys** → **Create API Key** e copie a chave (começa com `gsk_...`).
3. Crie o arquivo `src/secrets.h` com este conteúdo e cole a sua chave:

   ```cpp
   #pragma once
   #define GROQ_KEY    "cole_aqui_sua_chave_gsk"
   #define GROQ_MODEL  "openai/gpt-oss-20b"
   ```

4. Compile e grave. No menu, abra **Assistente IA**, aguarde o `online`, digite a pergunta e `ENTER`.

> O `GROQ_MODEL` é fácil de trocar caso o Groq descontinue o modelo — é só editar essa linha.
> A IA usa a mesma rede WiFi salva no **Sentinela da Rede**.

## ⌨️ Controles

| Tecla | Ação |
|-------|------|
| `,` `/` (ou `;` `.`) | Girar o carrossel do menu (esquerda / direita) |
| `ENTER` | Abrir a ferramenta / confirmar |
| `` ` `` (crase) | Voltar ao menu |
| `g` | Girar a tela (0–3) |

## 📷 Capturas

| DNS Resolver | Atualização OTA |
|:---:|:---:|
| ![DNS Resolver](docs/dns.jpg) | ![OTA](docs/ota.jpg) |
| **Anti-Tracker BLE** | **Detector de Deauth** |
| ![Anti-Tracker BLE](docs/tracker.jpg) | ![Detector de Deauth](docs/deauth.jpg) |
| **Terminal — Telnet** | **Terminal — Serial** |
| ![Terminal Telnet](docs/terminal_telnet.jpg) | ![Terminal Serial](docs/terminal_serial.jpg) |
| **Assistente IA** | **Logs** |
| ![Assistente IA](docs/ia.jpg) | ![Logs](docs/logs.jpg) |
| **Sentinela da Rede** | **Coordenação entre cards** |
| ![Sentinela da Rede](docs/sentinela.jpg) | ![Coordenação entre cards](docs/coordenacao.jpg) |
| **Detector de Áudio (2 cards)** | **Tela de desligar — BLUE TEAM** |
| ![Detector de Áudio](docs/audio.jpg) | ![Tela BLUE TEAM](docs/blueteam.jpg) |

| **Localizador de Sinal — caça-câmeras/bugs** | |
| :---: | :---: |
| ![Localizador de Sinal](docs/localizador.jpg) | |

## 📝 Licença

MIT — veja o arquivo [LICENSE](LICENSE).

## 👤 Autor

Feito por **Rodrigo (PU2RMM)** — radioamador, Pariquera-Açu/SP 🇧🇷

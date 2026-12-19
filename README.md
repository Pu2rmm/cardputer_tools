# Cardputer Tools

Conjunto de ferramentas **defensivas** de rede WiFi para o **M5Stack Cardputer**
(ADV e v1.1), com menu em carrossel. Feito em C++ com PlatformIO e a biblioteca
M5Cardputer.

> ⚠️ **Uso responsável.** Todas as ferramentas apenas **escutam** o ar: nenhuma
> delas envia pacotes, conecta ou interfere em qualquer rede. Use somente na sua
> própria rede ou com autorização do responsável. No Brasil, acessar ou atrapalhar
> redes e dispositivos de terceiros sem autorização é crime (Lei 12.737/2012).

## Ferramentas

### 📡 Radar WiFi
Analisador passivo de redes ao redor. Lista as redes por intensidade de sinal,
com canal e tipo de segurança, aponta redes abertas/WEP e mostra um gráfico de
ocupação dos canais com sugestão do melhor canal (1, 6 ou 11).

### 🛡️ Detector de Deauth
Monitor de ataques de desautenticação (deauth/disassoc). Coloca o rádio em modo
monitor, varre os canais e conta os quadros de deauth e disassoc que passam no ar,
mostrando a taxa por segundo, o gráfico por canal e a lista dos alvos (com o nome
da rede quando identificado). Dispara alerta visual e sonoro quando há atividade.

## Hardware

- M5Stack Cardputer ADV **ou** v1.1 (SoC ESP32-S3)
- Cabo USB-C para gravação

## Como compilar e gravar

1. Instale o [VS Code](https://code.visualstudio.com/) e a extensão **PlatformIO IDE**.
2. Abra esta pasta no VS Code.
3. Ajuste a porta em `platformio.ini` (`upload_port`), se necessário.
4. Clique em **Build** (✓) e depois em **Upload** (→).

## Controles

**Menu**
| Tecla | Ação |
|------|------|
| `;` / `.` | navegar entre as ferramentas |
| `Enter` | abrir a ferramenta |

**Dentro de uma ferramenta**
| Tecla | Ação |
|------|------|
| `` ` `` (esc) | voltar ao menu |
| `g` | girar a tela (0 a 3) |

**Radar WiFi:** `;`/`.` navega · `Enter` detalhes · `r` escaneia · `a` auto-scan

**Detector de Deauth:** `Tab` alterna gráfico/lista · `espaço` trava o canal ·
`;`/`.` muda canal (travado) ou navega na lista · `r` zera · `s` som

## Licença

MIT. Sinta-se livre para usar, modificar e compartilhar.

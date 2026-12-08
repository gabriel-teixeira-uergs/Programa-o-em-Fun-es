/*
 * ============================================================================
 * Disciplina: Programação em Funções
 * Instituição: UERGS (Universidade Estadual do Rio Grande do Sul)
 * Professor: Guilherme Cañete Vebber
 * Aluno: Gabriel de Castro Teixeira
 * Data: 07/12/2026
 * 
 * Trabalho: Sistema de Contenção de Alagamentos em Residências
 * Descrição: Programa em C desenvolvido para monitorar e gerenciar riscos 
 * de alagamento em residências.
 * ============================================================================
 */

#include <Wire.h>                 // Biblioteca para comunicação I2C (usada pelo LCD e RTC)
#include <RTClib.h>               // Biblioteca para controle do módulo de Relógio em Tempo Real (RTC)
#include <LiquidCrystal_I2C.h>    // Biblioteca para controle do display LCD via I2C

// Instancia os objetos do RTC e do LCD. 
// O LCD está no endereço I2C 0x27, com 16 colunas e 2 linhas.
RTC_DS3231 rtc; 
LiquidCrystal_I2C lcd(0x27, 16, 2); 

// Definição dos pinos do Arduino utilizados no hardware
const int PINO_SENSOR_FD10 = A0;  // Pino analógico A0 conectado ao sensor de nível de água (FD10)
const int PINO_RELE_BOMBA = 9;    // Pino digital 9 conectado ao relé que aciona a bomba d'água
const int PINO_ALERTA = 8;        // Pino digital 8 conectado a um LED, buzzer ou sirene de alerta

// --- CALIBRAÇÃO DO SENSOR ---
// Estes valores representam a leitura bruta do ADC (Conversor Analógico-Digital) do Arduino.
// 120 significa o tanque seco (0%) e 670 significa o tanque cheio (100%).
const int VALOR_ADC_SECO = 120;   
const int VALOR_ADC_CHEIO = 670;  

// --- LIMIARES EM PORCENTAGEM (%) ---
// Define a histerese do sistema para evitar que a bomba fique ligando e desligando toda hora.
const int LIMIAR_ALAGAMENTO = 85; // Liga a bomba se o nível chegar a 85%
const int LIMIAR_SEGURO = 30;     // Desliga a bomba se o nível cair para 30%

// --- HISTÓRICO E ESTRUTURAS ---
const int MAX_REGISTROS = 10;     // Define o tamanho do nosso buffer circular de histórico
int indiceAtual = 0;              // Variável para controlar a posição atual no vetor de histórico

// USO DE ENUMERAÇÃO
// O 'enum' cria um tipo de dado personalizado com valores fixos. 
// Isso facilita a leitura do código, pois em vez de usarmos números (0, 1, 2) para o estado, usamos nomes.
enum EstadoRisco {
  SEGURO,       // Valor 0
  ATENCAO,      // Valor 1
  RISCO_CHEIA   // Valor 2
};

// USO DE ESTRUTURA
// A 'struct' agrupa diferentes variáveis de tipos diferentes.
// Aqui, agrupamos data/hora, leitura bruta, porcentagem e o estado de risco de uma leitura.
struct RegistroNivel {
  DateTime dataHora;      // Objeto da biblioteca RTClib que guarda data e hora
  int nivelBruto;         // Valor lido diretamente do sensor (0 a 1023)
  int nivelPorcentagem;   // Valor convertido para porcentagem (0 a 100%)
  EstadoRisco estado;     // Variável que guarda o 'enum' definido acima
};

// PREPARAÇÃO PARA ALOCAÇÃO DINÂMICA
// Ponteiro que apontará para o nosso vetor de estruturas na memória RAM.
// Ele começa como NULL e só será alocado no setup().
RegistroNivel *historicoTanque = NULL; 

// --- FUNÇÃO COM PASSAGEM POR REFERÊNCIA ---
// O parâmetro "RegistroNivel *reg" é um ponteiro. Isso significa que passamos o ENDEREÇO DE MEMÓRIA
// da struct original para a função. Assim, qualquer alteração feita aqui reflete fora da função.
void processarLeitura(int leituraAnalogica, int porcentagem, DateTime horaAtual, RegistroNivel *reg) {
  // O operador '->' é usado para acessar os membros de uma struct quando temos um ponteiro.
  reg->dataHora = horaAtual;             
  reg->nivelBruto = leituraAnalogica;    
  reg->nivelPorcentagem = porcentagem;

  // Lógica para definir o estado de risco baseado nos limiares
  if (porcentagem >= LIMIAR_ALAGAMENTO) {
    reg->estado = RISCO_CHEIA;
  } else if (porcentagem > LIMIAR_SEGURO) {
    reg->estado = ATENCAO;
  } else {
    reg->estado = SEGURO;
  }
}

void setup() {
  Serial.begin(9600); // Inicia a comunicação serial para debug no monitor (9600 bps)
  Wire.begin();       // Inicia o barramento I2C

  lcd.init();         // Inicializa o display LCD
  lcd.backlight();    // Liga a luz de fundo do LCD
  lcd.setCursor(0, 0);// Posiciona o cursor na coluna 0, linha 0
  lcd.print("Calibrando...");

  // Verifica se o módulo RTC está conectado corretamente
  if (!rtc.begin()) {
    Serial.println("ERRO: Modulo RTC nao encontrado!");
    while (1); // Trava o programa aqui em loop infinito se o RTC não for encontrado
  }
  // Verifica se o RTC perdeu energia (ex: se a bateria acabou) e ajusta para a data/hora da compilação
  if (rtc.lostPower()) {
    rtc.adjust(DateTime(F(__DATE__), F(__TIME__)));
  }

  // Configura os pinos do relé e do alerta como SAÍDAS
  pinMode(PINO_RELE_BOMBA, OUTPUT);
  pinMode(PINO_ALERTA, OUTPUT);
  // Garante que ambos comecem DESLIGADOS
  digitalWrite(PINO_RELE_BOMBA, LOW);
  digitalWrite(PINO_ALERTA, LOW);

  // --- USO DE MEMÓRIA ALOCADA DINAMICAMENTE ---
  // A função malloc() reserva um bloco de memória na RAM do Arduino.
  // Calculamos: (Tamanho do vetor) * (Tamanho em bytes de UMA struct RegistroNivel).
  // O (RegistroNivel *) é um 'cast', avisando que o ponteiro retornado apontará para esse tipo de struct.
  historicoTanque = (RegistroNivel *)malloc(MAX_REGISTROS * sizeof(RegistroNivel));
  
  // Verificar se a alocação de memória falhou (ex: falta de RAM).
  if (historicoTanque == NULL) {
    Serial.println("Erro Fatal: Falha na alocacao de memoria!");
    while(1); // Trava o sistema se não houver memória
  }

  delay(1000); // Aguarda 1 segundo
  lcd.clear(); // Limpa o display
}

void loop() {
  DateTime agora = rtc.now(); // Lê a data e hora atual do módulo RTC
  
  // --- FILTRO DE LEITURA ---
  // O sensor analógico pode ter ruídos. Para estabilizar, fazemos 10 leituras e tiramos a média.
  long somaLeituras = 0;
  for (int i = 0; i < 10; i++) {
    somaLeituras += analogRead(PINO_SENSOR_FD10); // analogRead lê a tensão no pino A0 (0 a 1023)
    delay(10); // Pequena pausa entre as leituras
  }
  int leituraFiltrada = somaLeituras / 10; // Calcula a média aritmética

  // --- CÁLCULO DA PORCENTAGEM CALIBRADA ---
  // A função map() converte um número de um intervalo para outro. 
  // Converte a leitura (120 a 670) para uma escala de (0 a 100).
  int porcentagem = map(leituraFiltrada, VALOR_ADC_SECO, VALOR_ADC_CHEIO, 0, 100);
  // A função constrain() garante que o valor fique entre 0 e 100, mesmo se o sensor ler valores fora da curva.
  porcentagem = constrain(porcentagem, 0, 100);

  // --- DEBUG NO MONITOR SERIAL ---
  Serial.print("ADC Filtrado: ");
  Serial.print(leituraFiltrada);
  Serial.print(" | Porcentagem: ");
  Serial.println(porcentagem);

  // Cria uma struct local temporária para guardar os dados desta leitura atual
  RegistroNivel leituraTemporaria;
  
  // CHAMADA DA FUNÇÃO POR REFERÊNCIA]
  // Passamos os dados normais e, no último parâmetro, passamos o ENDEREÇO da struct (&leituraTemporaria).
  processarLeitura(leituraFiltrada, porcentagem, agora, &leituraTemporaria);

  // --- LÓGICA DE CONTROLE DO RELÉ ---
  if (leituraTemporaria.estado == RISCO_CHEIA) {
    digitalWrite(PINO_RELE_BOMBA, HIGH); // Liga a bomba (HIGH = 5V)
    digitalWrite(PINO_ALERTA, HIGH);     // Liga o alerta
  } 
  else if (leituraTemporaria.estado == SEGURO) {
    // Só executa o desligamento se a bomba estiver REALMENTE ligada.
    // O digitalRead() lê o estado atual do pino. Isso evita que o relé fique "batendo" (chattering).
    if (digitalRead(PINO_RELE_BOMBA) == HIGH) {
      digitalWrite(PINO_RELE_BOMBA, LOW);  // Desliga a bomba
      digitalWrite(PINO_ALERTA, LOW);      // Desliga o alerta
      delay(100); // Delay para evitar que o pico de tensão do relé trave o display I2C
    }
  } 

  // --- LÊ O ESTADO FÍSICO DA BOMBA PARA O DISPLAY ---
  // Lê se o pino do relé está em HIGH (ligado) ou LOW (desligado) e guarda numa variável booleana
  bool bombaLigada = (digitalRead(PINO_RELE_BOMBA) == HIGH);

  // --- ATUALIZAÇÃO DO DISPLAY LCD ---
  lcd.setCursor(0, 0);
  lcd.print("                "); // Imprime 16 espaços para limpar a linha 1
  lcd.setCursor(0, 0);
  
  // Imprime o nível e a porcentagem
  lcd.print("Niv:"); lcd.print(porcentagem); lcd.print("% ");
  
  // Imprime o estado com base no enum
  if (leituraTemporaria.estado == RISCO_CHEIA) lcd.print("RISCO");
  else if (leituraTemporaria.estado == ATENCAO) lcd.print("ATENCAO");
  else lcd.print("SEGURO");

  lcd.setCursor(0, 1);
  lcd.print("                "); // Imprime 16 espaços para limpar a linha 2
  lcd.setCursor(0, 1);
  
  // Formatação da hora (coloca um "0" na frente se for menor que 10, ex: 09:05:03)
  if (agora.hour() < 10) lcd.print("0"); lcd.print(agora.hour()); lcd.print(":");
  if (agora.minute() < 10) lcd.print("0"); lcd.print(agora.minute()); lcd.print(":");
  if (agora.second() < 10) lcd.print("0"); lcd.print(agora.second());
  lcd.print(" B:");
  
  // Imprime ON ou OFF baseado no estado do pino da bomba
  if (bombaLigada) lcd.print("ON "); else lcd.print("OFF");

  // --- SALVANDO NO HISTÓRICO (BUFFER CIRCULAR) ---
  // Salva a struct temporária no vetor alocado dinamicamente
  historicoTanque[indiceAtual] = leituraTemporaria;
  indiceAtual++;
  
  // Se o índice chegar ao máximo (10), ele volta para 0 (sobrescrevendo os dados mais antigos).
  // Isso se chama "Buffer Circular".
  if (indiceAtual >= MAX_REGISTROS) indiceAtual = 0;

  // --- EXIBIÇÃO NO MONITOR SERIAL ---
  // Exibe o histórico a cada 5 leituras
  if (indiceAtual % 5 == 0) { 
    Serial.println("\n--- Historico Recente ---");
    for (int i = 0; i < MAX_REGISTROS; i++) {
      // Verifica se aquela posição do vetor já foi preenchida alguma vez (unixtime > 0)
      if (historicoTanque[i].dataHora.unixtime() > 0) {
        Serial.print("[");
        Serial.print(i);
        Serial.print("] ");
        // Imprime a data e hora formatada
        Serial.print(historicoTanque[i].dataHora.day(), DEC);
        Serial.print("/");
        Serial.print(historicoTanque[i].dataHora.month(), DEC);
        Serial.print(" ");
        Serial.print(historicoTanque[i].dataHora.hour(), DEC);
        Serial.print(":");
        Serial.print(historicoTanque[i].dataHora.minute(), DEC);
        Serial.print(" | Nivel ADC: ");
        Serial.print(historicoTanque[i].nivelBruto);
        Serial.print(" (");
        Serial.print(historicoTanque[i].nivelPorcentagem);
        Serial.print("%) | Estado: ");
        
        // Operador ternário: (condição) ? valor_se_verdadeiro : valor_se_falso
        // Verifica o estado e imprime a string correspondente
        Serial.println(historicoTanque[i].estado == RISCO_CHEIA ? "RISCO" : 
                       (historicoTanque[i].estado == ATENCAO ? "ATENCAO" : "SEGURO"));
      }
    }
    Serial.println("--------------------------------------\n");
  }

  delay(1000); // Aguarda 1 segundo antes de iniciar o loop novamente
}
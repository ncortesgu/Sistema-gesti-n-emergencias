#ifndef ENCUESTA_H
#define ENCUESTA_H

#include <string>

/**
 * @brief Encuesta de satisfacción asociada a una emergencia ya atendida.
 *
 * La calificación va de 1 (muy mala) a 5 (excelente), igual de intuitivo
 * que una calificación de app de domicilios o de Uber.
 */
class Encuesta {
private:
    std::string id;
    std::string telefonoUsuario;
    std::string departamento;
    int calificacion;
    std::string comentario;

public:
    Encuesta();
    Encuesta(std::string id, std::string telefonoUsuario,
             std::string departamento, int calificacion,
             std::string comentario);

    // Getters
    std::string getId() const;
    std::string getTelefonoUsuario() const;
    std::string getDepartamento() const;
    int getCalificacion() const;
    std::string getComentario() const;

    // Setters
    void setId(std::string nuevoId);
    void setCalificacion(int nuevaCalificacion);
    void setComentario(std::string nuevoComentario);
};

#endif // ENCUESTA_H